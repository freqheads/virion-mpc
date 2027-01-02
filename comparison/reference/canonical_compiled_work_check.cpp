#include "virion/ti2_canonical_graph_construction.hpp"
#include "virion/ti2_canonical_source_mix.hpp"
#include "virion/ti2_canonical_work_gates.hpp"
#include "virion/ti2_compiled_source.hpp"
#include "dsp56kEmu/dsp.h"

#include <fstream>
#include <initializer_list>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string_view>
#include <type_traits>
#include <vector>

#ifdef VIRION_PHYSICAL_SOURCE_OWNER_CHECK
#include "../../tests/allocation_probe.hpp"
#endif

#ifdef VIRION_COMPILED_WORK_ENGINE
#include "virion/engine.hpp"
#include "virion/ti2_canonical_board_prelude.hpp"
#include "virion/ti2_canonical_control_service.hpp"
#include "virion/ti2_canonical_frame_service.hpp"
#include "virion/ti2_canonical_frame_utilities.hpp"
#include "virion/ti2_canonical_global_input.hpp"
#include "virion/ti2_canonical_global_input_mixer.hpp"
#include "virion/ti2_canonical_global_reset.hpp"
#include "virion/ti2_canonical_load_governor.hpp"
#include "virion/ti2_canonical_part_context.hpp"
#include "virion/ti2_canonical_pending_release.hpp"
#include "virion/ti2_canonical_post_cache_frame.hpp"
#include "virion/ti2_canonical_pre_output_frame.hpp"
#include "virion/ti2_canonical_selected_lfo_timing.hpp"
#include "virion/ti2_canonical_serial_sync.hpp"
#include "virion/ti2_canonical_source_clock_frame.hpp"
#include "virion/ti2_canonical_ring_marker_scan.hpp"
#include "virion/ti2_canonical_retained_midi_queue.hpp"
#include "virion/ti2_canonical_tempo_frame.hpp"
#include "virion/ti2_canonical_tempo_publication.hpp"
#include "virion/ti2_canonical_wait_esai.hpp"
#endif

namespace {
using namespace dsp56k;
namespace ti2 = virion::ti2;
namespace construction = ti2::canonical_graph_construction;
namespace compiler = ti2::descriptor_compiler;
namespace source = ti2::compiled_source;
namespace mix = ti2::canonical_source_mix;
namespace gates = ti2::canonical_work_gates;
static_assert(!g_useJIT, "Use matching FORCE_INTERPRETER archives");

constexpr unsigned controlTemplate = 0x56576;
constexpr unsigned workTemplate = 0x565ba;
constexpr unsigned masterCell = 0x1f67;
constexpr unsigned lengthCell = 0x1f68;
constexpr unsigned liveCell = 0x1f88;
constexpr unsigned callPc = 0x1ef0;
constexpr unsigned returnPc = 0x1ef2;
constexpr unsigned workBodyPc = 0xf59;

struct PrimarySites {
    unsigned frontend = 0, advanced = 0, ordinary = 0;
};

#ifdef VIRION_COMPILED_WORK_ENGINE
struct RejectResetCall {
    template<class Read,class Writes>
    auto operator()(unsigned,ti2::canonical_registers::State&,const Read&,Writes&) const noexcept {
        return ti2::canonical_global_reset::Status::unsupportedCall;
    }
};
#endif

void require(bool condition, const char* problem) {
    if (!condition) throw std::runtime_error(problem);
}

struct Reference {
    DefaultMemoryValidator validator;
    PeripheralsNop px, py;
    std::unique_ptr<Peripherals56367> serialY;
    std::unique_ptr<Peripherals56362> dmaPort;
    Memory memory{validator, 0x100000, 0x100000, 0x20000};
    DSP dsp;
    bool traceN4=false;
    unsigned lastN4Writer=0;
    bool traceN3=false;
    unsigned lastN3Writer=0;
    unsigned lastN3Predecessor=0;

    explicit Reference(bool activeCache = false,bool primaryTX = false)
        : serialY(primaryTX ? std::make_unique<Peripherals56367>() : nullptr),
          dmaPort(activeCache||primaryTX ? std::make_unique<Peripherals56362>(serialY.get()) : nullptr),
          dsp(memory, dmaPort ? static_cast<IPeripherals*>(dmaPort.get()) : &px,
                      serialY ? static_cast<IPeripherals*>(serialY.get()) : &py) {
        if(primaryTX){dmaPort->disableTimers(true);dmaPort->getEsaiClock().setEnabled(false);}
    }

    void seed(const char* path) {
        std::ifstream file(path);
        unsigned area, address, value;
        while (file >> std::hex >> area >> address >> value)
            memory.set(EMemArea(area), address, value);
        require(file.eof(), "malformed loader seed");
    }

    int get(EMemArea area, unsigned address) {
        return ti2::source_bindings::stored(memory.get(area, address));
    }

    unsigned bits(EMemArea area, unsigned address) {
        return unsigned(get(area, address)) & 0xffffffu;
    }

    void put(EMemArea area, unsigned address, int value) {
        memory.set(area, address, unsigned(value) & 0xffffffu);
    }

    unsigned reg(EReg location) {
        TReg24 value;
        require(dsp.readReg(location, value), "invalid register read width");
        return unsigned(value.var);
    }

    void reg(EReg location, unsigned value) {
        require(dsp.writeReg(location, TReg24(value & 0xffffffu)),
                "invalid register write width");
    }

    void resetRegisters() {
        reg(Reg_SR, 0);
        reg(Reg_SP, 0);
        require(dsp.writeReg(Reg_SC, TReg5(char(0))), "invalid SC write width");
        for (unsigned i = 0; i < 8; ++i) {
            reg(EReg(Reg_R0 + i), 0);
            reg(EReg(Reg_N0 + i), 0);
            reg(EReg(Reg_M0 + i), 0xffffff);
        }
        require(dsp.writeReg(Reg_A, TReg56(0)), "invalid A write width");
        require(dsp.writeReg(Reg_B, TReg56(0)), "invalid B write width");
        for (auto item : {Reg_X0, Reg_X1, Reg_Y0, Reg_Y1}) reg(item, 0);
    }

    void call(unsigned entry) {
        // One original DSP JSR stub in unused caller scratch. No work record
        // or threaded successor is replaced by a stop word.
        dsp.memWriteP(callPc, 0xbf080);
        dsp.memWriteP(callPc + 1, entry);
        dsp.setPC(callPc);
    }

    unsigned runTo(unsigned stop, PrimarySites* primary = nullptr, bool allowDma = false) {
        unsigned steps = 0;
        unsigned predecessor = 0;
        while (unsigned(dsp.getPC().var) != stop && steps < 200000) {
            const auto currentPC=unsigned(dsp.getPC().var);
            const auto priorN3=traceN3?reg(Reg_N3):0;
            const auto priorN4=traceN4?reg(Reg_N4):0;
            if (primary) {
                const unsigned pc = unsigned(dsp.getPC().var);
                primary->frontend += pc == 0x72f;
                primary->advanced += pc == 0x566c6;
                primary->ordinary += pc == 0x430;
            }
            dsp.execInterpreter();
            if(traceN3&&priorN3!=reg(Reg_N3)){
                lastN3Writer=currentPC;
                lastN3Predecessor=predecessor;
            }
            if(traceN4&&priorN4!=reg(Reg_N4))lastN4Writer=currentPC;
            predecessor=currentPC;
            ++steps;
        }
        if (unsigned(dsp.getPC().var) != stop) {
            std::cerr << "watchdog PC=" << std::hex << dsp.getPC().var
                      << " R3=" << reg(Reg_R3) << " R5=" << reg(Reg_R5)
                      << " expected=" << stop << std::dec << '\n';
            throw std::runtime_error("original step bound");
        }
        if (!allowDma) require(!dsp.hasPendingInterrupts(), "unexpected pending interrupt");
        return steps;
    }

    void runToDispatch(unsigned stop, unsigned cursor) {
        for (unsigned steps = 0; steps < 200000; ++steps) {
            require(dsp.getPC().var != 0, "dispatch visited the boot vector");
            dsp.execInterpreter();
            if (unsigned(dsp.getPC().var) == stop && reg(Reg_R3) == cursor) {
                require(reg(Reg_R5) == stop, "threaded R5 disagrees with PC");
                return;
            }
        }
        throw std::runtime_error("actual threaded dispatch was not observed");
    }
};

void prepareConstruction(Reference& ref, unsigned firstModel, unsigned secondModel) {
    const auto x = [&](unsigned address, int value) { ref.put(MemArea_X, address, value); };
    // Same linked allocator, program relocation and fixup fixture contracts as
    // canonical_graph_construction_check.cpp. Port templates come from the
    // authenticated loader. P565BA is not assembled or edited by the fixture.
    x(0x53981, 0);
    x(0x53982, 0);
    x(0x53983, 0x80000);
    x(0x53984, 0x6000);
    x(0x53b03, 0x53983);
    x(0x53b04, 0x53985);
    x(0x53b05, 0x53b03);
    x(0x53b06, 0x20000);
    x(0x57d05, 0x57cfd);
    x(0x57d06, 0x57cff);
    x(0x57cfd, 0x124c);
    x(0x57cfe, 0x9b4);
    x(0x1f8c, 0x72000);
    x(0x1f8d, 0x72000);
    x(0x1f8e, 0x72800);
    x(0x1f97, 0x73000);
    x(0x1f98, 0x73000);
    x(0x1f99, 0x73800);
    x(0x1f9a, 0xe00);
    x(0x1f9b, 0);
    x(0x1f9c, 0);
    x(0x54d04, 0x75000);
    x(0x54d05, 0x75000);
    x(0x54d06, 0x75800);
    x(0x54d07, 0x77000);
    x(0x54d08, 0);
    x(0x54dba, 0x74000);
    x(0x54dbb, 0x74000);
    x(0x54dbc, 0x74800);
    x(0x57da3, 0xc00);
    x(0x1f4e, 0);
    x(0x1f04, 0x10000);
    x(0x1f03, 0);
    x(0x54132, 0x6f900);
    x(0x1f3a, 0x100000);
    x(0x1f63, controlTemplate);
    x(0x1f66, workTemplate);
    x(0x56684, int(firstModel << 16));
    x(0x56689, int(secondModel << 16));
    ref.put(MemArea_Y, 0x16, 1);
    ref.put(MemArea_Y, 0x17, 0x7fffff);
}

void qualifyPhysicalBinding(Reference& ref, unsigned master, unsigned length) {
    constexpr int workGeometry = 9;
    const auto read = [&](unsigned address) -> std::optional<int> {
        if (address >= 0xc0000) return {};
        return ref.get(MemArea_X, address);
    };
    const auto writable = [](unsigned address) { return address < 0xc0000; };
    compiler::Registers registers{master, 0};
    compiler::Addressing addressing;
    addressing.actual = true;
    addressing.m.fill(0xffffff);
    auto binding = std::make_unique<compiler::Journal>();
    // Original P5519D/P551BD bind the master WORK graph by calling these
    // bodies. The fixture's other graphs do not participate in this liveness
    // cohort. Their independent global allocation is represented by X54D07.
    require(compiler::census(read, writable, *binding, registers, 1, addressing) ==
                compiler::Status::applied,
            "native work census rejected");
    registers.r4 = master;
    require(compiler::physical(read, writable, *binding, registers, 1,
                               workGeometry, addressing) == compiler::Status::applied,
            "native work physical binding rejected");
    require(compiler::initializeGlobals(read, writable, *binding, addressing) ==
                compiler::Status::applied,
            "native work globals rejected");
    ref.resetRegisters();
    ref.put(MemArea_Y, 0x2c, workGeometry);
    ref.reg(Reg_R4, master);
    ref.call(0x54c2a);
    ref.runTo(returnPc);
    ref.reg(Reg_R4, master);
    ref.call(0x54c72);
    ref.runTo(returnPc);
    require(ref.reg(Reg_R4) == registers.r4 && int(ref.reg(Reg_Y0)) == registers.y0,
            "original/native physical binding return differs");
    ref.call(0x54d3f);
    ref.runTo(returnPc);
    for (unsigned i = 0; i < binding->size(); ++i) {
        const auto address = binding->at(i)->address;
        require(binding->latest(address) == ref.get(MemArea_X, address),
                "original/native final physical binding words differ");
    }
    require(registers.r4 == master + length, "work physical binder did not reach terminal");
    std::cout << "PASS original work census/physical/global binding; journal_stores="
              << binding->size() << " scratch_words=" << registers.y0 << std::endl;
}

void qualifyConstruction(Reference& ref, const compiler::Emission& manifest,
                         unsigned master, unsigned live, unsigned length) {
    require(master && live && master != live && length && length <= 0x1000,
            "distinct bounded master/live blocks missing");
    require(manifest.nodeCount && manifest.nodes[0].record == master,
            "compiler metadata does not identify the original master graph");
    for (unsigned i = 0; i < length; ++i)
        require(ref.get(MemArea_X, master + i) == ref.get(MemArea_X, live + i),
                "original graph copy is not exact");
    for (unsigned i = 0; i < manifest.nodeCount; ++i) {
        const auto& node = manifest.nodes[i];
        const unsigned address = live + (node.record - master);
        require(node.record >= master && node.record - master < length,
                "node outside original graph");
        require(node.hasRuntime && ref.get(MemArea_X, address) == node.runtime,
                "emitted node runtime does not match live record");
        // Records, constructors and symbolic ownership only. Firmware
        // argument/history payload and any rendered sample words stay local.
        std::cout << "node offset=" << std::hex << (node.record - master)
                  << " constructor=" << node.constructor
                  << " runtime=" << ref.bits(MemArea_X, address)
                  << " descriptor=" << node.descriptor
                  << " arguments=" << std::dec << node.count << " source=";
        if (node.source == compiler::noSource) std::cout << "none";
        else std::cout << node.source;
        std::cout << '\n';
    }
}

void qualifyPrefix(Reference& ref, const compiler::Emission& manifest, unsigned live) {
    const auto startsWith = [&](unsigned constructor, unsigned original, unsigned words) {
        for (unsigned i = 0; i < manifest.nodeCount; ++i) {
            const auto& node = manifest.nodes[i];
            if (node.constructor != constructor) continue;
            const unsigned relocated = unsigned(node.runtime);
            require(relocated != original, "fragment was not relocated");
            for (unsigned word = 0; word < words; ++word)
                require(ref.get(MemArea_P, relocated + word) == ref.get(MemArea_P, original + word),
                        "copied fragment does not begin with original runtime instructions");
            return;
        }
        throw std::runtime_error("relocated fragment missing");
    };
    // Compare up to the first metadata store/branch boundary; absolute-target
    // relocation and the fragment's remaining body have separate checks.
    startsWith(0x563d6, 0x563dd, 7);
    startsWith(0x5641a, 0x56421, 6);
    const unsigned prefixPc = unsigned(manifest.nodes[0].runtime);
    ref.runTo(prefixPc);
    require(ref.reg(Reg_R3) == live + 1 && ref.reg(Reg_R5) == prefixPc,
            "actual P0F59 prefix dispatch did not reach the relocated voice entry");
    std::cout << "PASS original work prefix dispatch and both relocated fragment bodies: "
              << "R3=" << std::hex << ref.reg(Reg_R3)
              << " R5=" << ref.reg(Reg_R5) << " M6=" << ref.reg(Reg_M6)
              << " SR=" << ref.reg(Reg_SR) << std::dec << '\n';
}

struct NativeMemory {
    // Independent memory after one initial copy of the original loader plus
    // prepared fixture. External X/Y alias in the genuine MMU and here.
    std::vector<int> x = std::vector<int>(0xc0000), y = std::vector<int>(0x20000);
#ifdef VIRION_COMPILED_WORK_ENGINE
    std::vector<int> p = std::vector<int>(0x20000);
#endif

    explicit NativeMemory(Reference& ref) {
        for (unsigned i = 0; i < x.size(); ++i) x[i] = ref.get(MemArea_X, i);
        for (unsigned i = 0; i < y.size(); ++i) y[i] = ref.get(MemArea_Y, i);
#ifdef VIRION_COMPILED_WORK_ENGINE
        for (unsigned i = 0; i < p.size(); ++i) p[i] = ref.get(MemArea_P, i);
#endif
    }

    int read(source::Space bank, unsigned address) const {
        return bank == source::Space::x || address >= 0x20000 ? x.at(address) : y.at(address);
    }

    void put(source::Space bank, unsigned address, int word) {
        (bank == source::Space::x || address >= 0x20000 ? x : y).at(address) = word;
    }

    std::size_t comparedWords() const noexcept {
#ifdef VIRION_COMPILED_WORK_ENGINE
        return x.size() + y.size() + p.size();
#else
        return x.size() + y.size();
#endif
    }

    template<class Journal>
    void publish(const Journal& writes) {
        for (std::size_t i = 0; i < writes.size(); ++i) {
            const auto* write = writes.at(i);
#ifdef VIRION_COMPILED_WORK_ENGINE
            if ((write->address >> 24) == 2) {
                p.at(write->address & 0xffffffu) = write->value;
                continue;
            }
#endif
            put(write->address >> 24 ? source::Space::y : source::Space::x,
                write->address & 0xffffffu, write->value);
        }
    }

    void compare(Reference& ref) const {
        const auto bank = [&](const auto& expected, EMemArea area) {
            for (unsigned i = 0; i < expected.size(); ++i) {
                if (expected[i] == ref.get(area, i)) continue;
                std::cerr << "memory mismatch area=" << unsigned(area)
                          << " address=" << std::hex << i << std::dec << '\n';
                throw std::runtime_error("retained work image mismatch");
            }
        };
        bank(x, MemArea_X);
        bank(y, MemArea_Y);
#ifdef VIRION_COMPILED_WORK_ENGINE
        bank(p, MemArea_P);
#endif
    }
};

#ifdef VIRION_PHYSICAL_SOURCE_OWNER_CHECK
// Comparison-only admission of the declared reference fixture. Run the
// source and gain visits against one retained physical image after this copy.
// No subsequent original reads are supplied to either native kernel.
namespace physical = ti2::canonical_memory;
struct RetainedPhysicalMemory {
    explicit RetainedPhysicalMemory(Reference& ref) {
        require(owner.prepare(nullptr, 0) == physical::Status::applied, "physical owner setup");
        for (const auto area : {physical::Area::x, physical::Area::y, physical::Area::p}) {
            const auto limit = area == physical::Area::x ?
                physical::Owner::end : physical::Owner::externalBegin;
            for (unsigned at = 0; at < limit; ++at)
                require(owner.write(area, at, ref.get(referenceArea(area), at)) ==
                            physical::Status::applied, "physical owner fixture word");
        }
    }

    std::optional<int> read(source::Space bank, unsigned address) const noexcept {
        return owner.read(bank, address);
    }

    void put(source::Space bank, unsigned address, int word) {
        require(owner.write(physical::Area(unsigned(bank)), address, word) ==
                    physical::Status::applied, "physical owner control edit");
    }

    template<class Journal>
    void publish(const Journal& writes) {
        require(owner.publish(writes) == physical::Status::applied, "physical owner publication");
    }

    std::size_t comparedWords() const noexcept { return physical::Owner::physicalWords; }

    void compare(Reference& ref) const {
        for (const auto area : {physical::Area::x, physical::Area::y, physical::Area::p}) {
            const auto limit = area == physical::Area::x ?
                physical::Owner::end : physical::Owner::externalBegin;
            for (unsigned at = 0; at < limit; ++at) {
                if (owner.read(area, at) == ref.get(referenceArea(area), at)) continue;
                std::cerr << "physical image mismatch area=" << unsigned(area)
                          << " address=" << std::hex << at << std::dec << '\n';
                throw std::runtime_error("retained physical image mismatch");
            }
        }
    }

private:
    static EMemArea referenceArea(physical::Area area) noexcept {
        return area == physical::Area::p ? MemArea_P :
               area == physical::Area::y ? MemArea_Y : MemArea_X;
    }
    physical::Owner owner;
};

template<class Call>
auto withNoAllocations(const Call& call) {
    allocation_probe::allocations = 0;
    allocation_probe::trackAllocations = true;
    const auto result = call();
    allocation_probe::trackAllocations = false;
    require(allocation_probe::allocations == 0, "retained source or publication allocated");
    return result;
}
#endif

template<class Memory = NativeMemory>
void qualifyRetainedSources(Reference& ref, const compiler::Emission& manifest,
                            source::LiveRecords records) {
    constexpr unsigned frames = 64;
    const auto x = [&](unsigned address, int value) { ref.put(MemArea_X, address, value); };
    const auto y = [&](unsigned address, int value) { ref.put(MemArea_Y, address, value); };
    for (const auto setting : std::array<std::pair<unsigned, int>, 13>{
        {{0x16, 1}, {0x17, 0x7fffff}, {0x20, 6}, {0x22, frames}, {0x23, frames * 128},
         {0x24, frames - 1}, {0x25, frames / 2}, {0x26, frames / 2 - 1}, {0x27, 0},
         {0x43, 0x18b4ec}, {0x59219, 65536}, {0x4a, 0x126201}, {0x4b, 0x322d7}}})
        y(setting.first, setting.second);
    // Actual P566C6 controls are a separate upstream endpoint. Supply only
    // their working words here. Identity zero selects the nonzero original
    // resident ROM waveform at P5FB87, with no manufactured cache table.
    x(0x566b9, 0x200000);
    x(0x566ba, 0x300000);
    x(0x566bb, 0);
    x(0x566bc, 0);
    x(0x566bd, 0);
    x(0x566be, 0);
    x(0x566c3, 65536);
    require(!ref.bits(MemArea_X, 0x5ff2b), "ROM source zero contract changed");

    const auto live = [&](unsigned masterAddress) {
        return records.live + (masterAddress - records.master);
    };
    const auto& classic = manifest.nodes[manifest.sources[0].firstNode];
    require(classic.constructor == 0x5678c, "Classic copy node missing");
    const auto classicInput = ref.bits(MemArea_X, live(classic.arguments));
    std::cout << "classic port addresses input=" << std::hex << classicInput
              << " output=" << ref.bits(MemArea_X, live(classic.arguments + 1))
              << std::dec << std::endl;
    const auto& phase = manifest.nodes[manifest.sources[1].firstNode + 2];
    require(phase.constructor == 0x58f42, "Wavetable retained phase node missing");
    const auto initWord = live(phase.arguments);
    const auto phaseWord = live(phase.arguments + 7);
#ifdef VIRION_PHYSICAL_SOURCE_OWNER_CHECK
    constexpr bool physicalOwner = std::is_same_v<Memory, RetainedPhysicalMemory>;
    if constexpr (physicalOwner) {
        require(ref.get(MemArea_X, ref.bits(MemArea_X, initWord + 1)) == 0,
                "retained physical cohort needs the original random-phase selector");
        x(initWord, 0x10000);
    }
#else
    static_cast<void>(initWord);
#endif
    for (unsigned i = 0; i < frames + 2; ++i)
        y(classicInput + i, int((i * 61) % 193) * 2048 - 0x30000);
    auto native = std::make_unique<Memory>(ref);
    const auto read = [&](source::Space bank, unsigned address) -> std::optional<int> {
        if (address >= 0xc0000) return {};
        return native->read(bank, address);
    };
    auto writes = std::make_unique<source::Journal>();
    const auto& gain = manifest.nodes[manifest.sources[1].firstNode + manifest.sources[1].nodeCount];
    require(gain.constructor == 0x5af4f, "active Wavetable gain successor missing");
    const auto gainControl = ref.bits(MemArea_X, live(gain.arguments));
    require(gainControl == 0x566bf, "Wavetable gain is not its actual descriptor control");
    const auto masterGainHistory = ref.get(MemArea_X, gain.arguments + 3);
    unsigned visits = 0, movingPhase = 0, classicNonzero = 0, waveNonzero = 0;
    unsigned mixerVisits = 0, mixerNonzero = 0, gainChanges = 0;
#ifdef VIRION_PHYSICAL_SOURCE_OWNER_CHECK
    unsigned randomAdvances = 0, randomHolds = 0, rollbackChecks = 0;
    const auto randomPair = [&]() {
        return std::array<int, 2>{{ref.get(MemArea_Y, 0x4a), ref.get(MemArea_Y, 0x4b)}};
    };
#endif
    for (unsigned turn = 0; turn < 4; ++turn) {
        const int pitch = 0x200000 + int(turn * 0x60000);
        const int target = std::array<int, 4>{{0x200000, 0x200000, 0, -0x200000}}[turn];
        x(0x566b9, pitch);
        native->put(source::Space::x, 0x566b9, pitch);
        x(gainControl, target);
        native->put(source::Space::x, gainControl, target);
#ifdef VIRION_PHYSICAL_SOURCE_OWNER_CHECK
        if constexpr (physicalOwner) {
            if (turn == 2) {
                // Author a graph re-arm only. The same RAM graph consumes the
                // existing random pair. This is not a cold boot or MIDI event.
                x(initWord, 0x10000);
                native->put(source::Space::x, initWord, 0x10000);
            }
        }
#endif
        for (unsigned i = 0; i < manifest.sourceCount; ++i) {
            const auto& invocation = manifest.sources[i];
            const auto entryRecord = live(invocation.firstRecord);
            const auto entryPc = ref.bits(MemArea_X, entryRecord);
            const auto successor = live(invocation.endRecord);
            const auto successorPc = ref.bits(MemArea_X, successor);
            const auto phaseBefore = ref.get(MemArea_X, phaseWord);
            require(manifest.nodes[invocation.firstNode + invocation.nodeCount].source ==
                        compiler::noSource,
                    "cohort must exercise an actual non-source successor");
            ref.resetRegisters();
            ref.reg(Reg_SR, 0x300);
            ref.reg(Reg_R3, entryRecord + 1);
            ref.reg(Reg_R5, entryPc);
            ref.dsp.setPC(entryPc);
            writes->clear();
            source::Result output;
            const auto render = [&]() {
                return source::processLive(manifest, records, entryPc, entryRecord + 1,
                                           read, *writes, output);
            };
#ifdef VIRION_PHYSICAL_SOURCE_OWNER_CHECK
            const auto randomBefore = randomPair();
            if constexpr (physicalOwner) {
                if (turn == 1 && invocation.model == 2) {
                    // Remove one of the resident samples at the render node,
                    // after the preceding phase and selection stores staged.
                    unsigned omittedSample = 0;
                    const auto missingSample = [&](source::Space area, unsigned at) -> std::optional<int> {
                        if (!omittedSample && area == source::Space::x &&
                            at >= 0x5f786 && at < 0x5fb87) {
                            omittedSample = at;
                            return {};
                        }
                        return read(area, at);
                    };
                    constexpr unsigned retainedWord = 0x566b9;
                    require(writes->stage(retainedWord, pitch), "rollback prefix journal");
                    output.r5 = successorPc;
                    const auto rejected = withNoAllocations([&]() {
                        return source::processLive(manifest, records, entryPc, entryRecord + 1,
                                                   missingSample, *writes, output);
                    });
                    require(rejected == source::Status::missingWord && omittedSample &&
                                writes->size() == 1 && writes->latest(retainedWord) == pitch &&
                                output.r5 == successorPc && output.nodes == 0,
                            "late sample rejection changed the journal or result");
                    native->compare(ref);
                    writes->clear();
                    ++rollbackChecks;
                }
            }
            const auto status = physicalOwner ? withNoAllocations(render) : render();
#else
            const auto status = render();
#endif
            ref.runTo(successorPc);
            std::cout << "source turn=" << turn << " model=" << invocation.model
                      << " next_R3=" << std::hex << ref.reg(Reg_R3)
                      << " next_R5=" << ref.reg(Reg_R5)
                      << " exit_M6=" << ref.reg(Reg_M6) << std::dec << std::endl;
            if (status != source::Status::applied) {
                const auto& first = manifest.nodes[invocation.firstNode];
                const auto& next = manifest.nodes[invocation.firstNode + invocation.nodeCount];
                std::cerr << "live source rejected model=" << invocation.model
                          << " status=" << unsigned(status)
                          << " invocation_completed=" << invocation.completed
                          << " first_offset=" << std::hex << invocation.firstRecord - records.master
                          << " first_record=" << first.record - records.master
                          << " first_arguments=" << first.arguments - records.master
                          << " first_count=" << first.count
                          << " end_offset=" << invocation.endRecord - records.master
                          << " successor_record=" << next.record - records.master
                          << " successor_arguments=" << next.arguments - records.master
                          << " successor_count=" << next.count << std::dec
                          << " directory_valid=" << source::detail::validDirectory(manifest)
                          << " span_valid=" << source::detail::validSpan(records)
                          << " successor_valid="
                          << source::detail::validSuccessor(next, invocation.endRecord,
                                                           records.master + records.words)
                          << " valid_first="
                          << source::detail::validRecord(first, invocation.firstRecord,
                                                         invocation.endRecord)
                          << " valid_constructor=" << source::detail::validConstructor(first)
                          << " geometry=" << *read(source::Space::y, 0x16) << ','
                          << *read(source::Space::y, 0x22) << ',' << *read(source::Space::y, 0x25)
                          << ',' << *read(source::Space::y, 0x27) << '\n';
                throw std::runtime_error("native controlled source rejected");
            }
#ifdef VIRION_PHYSICAL_SOURCE_OWNER_CHECK
            if constexpr (physicalOwner) {
                withNoAllocations([&]() {
                    native->publish(*writes);
                    return true;
                });
            } else
#endif
                native->publish(*writes);
            require(ref.reg(Reg_R3) == output.r3 && ref.reg(Reg_R5) == output.r5 &&
                        output.successorRecord == successor && output.r3 == successor + 1 &&
                        output.r5 == successorPc,
                    "original/native successor PC, live R3 or R5 differs");
            native->compare(ref);
#ifdef VIRION_PHYSICAL_SOURCE_OWNER_CHECK
            if constexpr (physicalOwner) {
                if (invocation.model == 2) {
                    const bool advanced = randomPair() != randomBefore;
                    require(advanced == (turn == 0 || turn == 2),
                            "Wavetable did not use the retained random pair at source re-arm");
                    randomAdvances += advanced;
                    randomHolds += !advanced;
                }
            }
#endif
            auto& nonzero = invocation.model == 0 ? classicNonzero : waveNonzero;
            for (unsigned frame = 0; frame < output.frames; ++frame)
                if (ref.get(MemArea_X, output.output + output.offset + frame)) ++nonzero;
            if (invocation.model == 2 && ref.get(MemArea_X, phaseWord) != phaseBefore) ++movingPhase;
            require(ref.get(MemArea_X, phase.arguments + 7) == 0,
                    "live phase leaked into master record");
            if (invocation.model == 2) {
                // Continue directly from the reference's real R3/R5. The
                // source and gain share the same retained native and original
                // memories. The next gate is neither skipped nor replaced
                // in the fixture; it is the comparison stop boundary.
                const auto argBase = live(gain.arguments);
                const auto gainHistory = argBase + 3;
                const auto before = ref.get(MemArea_X, gainHistory);
                writes->clear();
                mix::Result copied;
                require(mix::process(gain, successor, read, *writes, copied) == mix::Status::applied,
                        "native gain successor rejected");
                native->publish(*writes);
                ref.runTo(copied.r5);
                require(ref.reg(Reg_R3) == copied.r3 && ref.reg(Reg_R5) == copied.r5 &&
                            copied.successorRecord == successor + 5,
                        "gain successor's real continuation differs");
                native->compare(ref);
                const auto gainOutput = ref.bits(MemArea_X, argBase + 2);
                for (unsigned frame = 0; frame < output.frames; ++frame)
                    if (ref.get(MemArea_X, gainOutput + output.offset + frame)) ++mixerNonzero;
                if (ref.get(MemArea_X, gainHistory) != before) ++gainChanges;
                require(ref.get(MemArea_X, gainHistory) == target &&
                            ref.get(MemArea_X, gain.arguments + 3) == masterGainHistory,
                        "gain history failed to stay in the live record");
                std::cout << "mixer turn=" << turn << " constructor=5af4f "
                          << " next_R3=" << std::hex << copied.r3 << " next_R5=" << copied.r5
                          << std::dec << '\n';
                ++mixerVisits;
            }
            ++visits;
        }
    }
    require(visits == 8 && movingPhase == 4 && classicNonzero && waveNonzero,
            "retained mixed source witness is vacuous");
    std::cout << "PASS actual relocated controlled sources, real successor boundary and independent "
              << "retained X/Y state: visits=" << visits << " moving_phase=" << movingPhase
              << " classic_nonzero=" << classicNonzero << " wave_nonzero=" << waveNonzero
              << " image_words_per_visit=" << native->comparedWords() << '\n';
    require(mixerVisits == 4 && mixerNonzero && gainChanges == 3,
            "actual Wavetable gain witness is vacuous");
    std::cout << "PASS direct Wavetable-to-gain continuation: mixer_visits=" << mixerVisits
              << " nonzero=" << mixerNonzero << " history_changes=" << gainChanges << '\n';
#ifdef VIRION_PHYSICAL_SOURCE_OWNER_CHECK
    if constexpr (physicalOwner) {
        require(randomAdvances == 2 && randomHolds == 2 && rollbackChecks == 1,
                "retained physical owner witness is vacuous");
        std::cout << "PASS persistent physical source and gain image: source_visits=" << visits
                  << " gain_visits=" << mixerVisits << " random_advances=" << randomAdvances
                  << " random_holds=" << randomHolds << " late_missing_sample_rollbacks=" << rollbackChecks
                  << " exact_image_words=" << (visits + mixerVisits + rollbackChecks) * native->comparedWords()
                  << " source_and_publication_allocations=0\n";
    }
#endif
}

constexpr unsigned voicePart = 0x70040, voiceExpanded = 0x45c80;

void prepareVoiceVisit(Reference& ref, unsigned firstModel = 0) {
    // A compact ordinary-quality caller derived from
    // canonical_work_voice_graph_check.cpp. Keep the original two 563DD/56421
    // source producers and the actual work-body continuation in this cohort.
    constexpr unsigned part = voicePart, partY = part + 0x169;
    constexpr unsigned physical = 0x50, expanded = voiceExpanded;
    const auto x = [&](unsigned address, int value) { ref.put(MemArea_X, address, value); };
    const auto y = [&](unsigned address, int value) { ref.put(MemArea_Y, address, value); };
    for (unsigned at = part - 0x40; at < partY + 0x130; ++at) x(at, 0);
    for (unsigned i = 0; i < 50; ++i) {
        x(physical + i, 0);
        y(physical + i, 0);
    }
    for (unsigned i = 0; i < 59; ++i) x(expanded + i, 0);
    x(0, part);
    y(0, partY);
    x(2, physical);
    y(2, expanded);
    x(0x1f8b, physical);
    x(0x1f84, 0);
    x(0x1f86, 0x7fffff);
    x(0x1f74, 0x10000);
    x(0x1f50, 0x90000);
    x(0x1f51, 0x92000);
    x(0x484b5, 0x3e8000);
    x(0x484b7, 0);
    x(0x4816d, 0);
    x(0x485a3, 0);
    x(0x46d02, 0xbe8);
    x(0x46d04, 0xbf7);
    x(0x54139, 0);
    y(0x55247, 0x4a000);
    x(0x55249, 0);
    x(0x5524a, 0);
    y(0x56267, 9);
    y(0x4856b, 7);
    y(0x4856c, 512);
    y(0x4856d, 511);
    y(0x4856e, 256);
    y(0x4856f, 9);
    y(0x48570, 0);
    y(0x48571, 0);
    y(0x20, 9);
    y(0x22, 512);
    y(0x23, 65536);
    y(0x24, 511);
    y(0x25, 256);
    y(0x26, 255);
    y(0x27, 0);
    y(0x545fd, 0);
    y(0x46a5c, 64);
    y(0x46a5d, 1);
    y(0x46a5e, 0);
    y(0x481a4, 0);
    x(part, 0x200000);
    y(partY, 0x200000);
    y(partY - 1, -0x800000);
    x(part + 4, ref.get(MemArea_Y, 0x40002) + 0x400000);
    x(part + 5, ref.get(MemArea_Y, 0x40003));
    x(part + 9, 0x685);
    x(part + 0x127, int(firstModel << 16));
    y(partY + 0x127, 0x20000);
    x(part + 0x1f, 0xa58);
    x(part + 0x20, 0xa92);
    x(part + 0x21, 0xa58);
    x(part + 0x22, 0xaf1);
    y(partY + 0x1f, 0x46af4);
    y(partY + 0x20, 0xb3a);
    y(partY + 0x21, 0x46af4);
    x(part + 0x23, 0x200000);
    x(part + 0x24, 0x101);
    x(part + 0x25, 256);
    y(partY + 0x25, 0x45b61);
    x(part + 0x26, 0x40000);
    x(part + 0x27, 0x200000);
    y(partY + 0x111, 0x10000);
    x(part - 0x28, 0x1000);
    x(0x48163, 1);
    y(physical + 0x12, 0x400000);
    x(physical + 0x2b, expanded);
    x(physical + 0x2c, part);
    x(physical + 0x2e, 60 * 65536);
    x(physical + 0x26, 0x430000);
    x(physical + 0x27, 0x36000);
    y(physical + 0x27, 0x600);
    x(physical + 0x28, 0xf0000);
    y(physical + 0x28, 0x100000);
    y(physical + 0x29, 0x100000);
    for (unsigned lane = 0; lane < 4; ++lane) {
        const unsigned stage = part - 0x40 + 2 * lane;
        const unsigned position = physical + 3 * lane;
        x(position, 0x200000);
        x(position + 1, stage);
        x(stage, 0x1000);
        y(stage + 0x169, 0x7fffff);
    }
    for (unsigned lane = 0; lane < 3; ++lane) {
        const auto lfo = part - 0x27 + 8 * lane;
        x(lfo, 0x100000);
        x(lfo + 1, 0x4f51a);
        x(lfo + 3, 2);
        x(lfo + 4, 0x100000);
        y(lfo + 0x169, 0x300000);
    }
}

void beginOriginalTransition(Reference& ref) {
    ref.resetRegisters();
    ref.reg(Reg_R7, 0x4a800);
    ref.put(MemArea_X, 0x1f7e, 0x30000);
    ref.put(MemArea_X, 0x1f7f, 0x50000);
    require(ref.dsp.writeReg(Reg_A, TReg56(0x30000ULL << 24)), "current mode A");
    require(ref.dsp.writeReg(Reg_B, TReg56(0x50000ULL << 24)), "previous mode B");
    ref.call(0x543d0);
}

#ifndef VIRION_COMPILED_WORK_ENGINE
void compareOriginalMixerPath(Reference& ref, const compiler::Emission& manifest,
                              source::LiveRecords records) {
    const auto readNode = [&](unsigned address) -> const compiler::EmittedNode& {
        require(address >= records.live && address - records.live < records.words,
                "work dispatch left the allocated live range");
        const unsigned master = records.master + (address - records.live);
        for (unsigned i = 0; i < manifest.nodeCount; ++i)
            if (manifest.nodes[i].record == master) return manifest.nodes[i];
        throw std::runtime_error("original dispatch points between compiler records");
    };
    const auto entry = records.live + manifest.nodes[1].record - records.master;
    ref.runToDispatch(unsigned(manifest.nodes[1].runtime), entry + 1);
    // This one snapshot is the authentic original voice source/descriptor
    // producer boundary. Everything thereafter evolves independently until
    // the next fixed 56421 voice/control body. No gates or ports are primed.
    auto native = std::make_unique<NativeMemory>(ref);
    const auto read = [&](source::Space bank, unsigned address) -> std::optional<int> {
        if (address >= 0xc0000) return {};
        return native->read(bank, address);
    };
    auto writes = std::make_unique<source::Journal>();
    unsigned visited = 0, compiled = 0, mixed = 0, gated = 0;
    std::array<unsigned, 2> signal{};
    while (visited < manifest.nodeCount) {
        const unsigned r3 = ref.reg(Reg_R3);
        require(r3 != 0, "original work lost R3");
        const auto& node = readNode(r3 - 1);
        const auto pc = unsigned(ref.dsp.getPC().var);
        require(pc == unsigned(node.runtime) && pc == ref.reg(Reg_R5), "original resume disagrees with live record");
        if (node.constructor == 0x5641a) break;
        writes->clear();
        unsigned nextR3 = 0, nextR5 = 0, outputAddress = 0, outputFrames = 0, sourceIndex = 0;
        if (node.source != compiler::noSource) {
            source::Result result;
            require(source::processLive(manifest, records, pc, r3, read, *writes, result) ==
                        source::Status::applied,
                    "native source on original-selected work path rejected");
            nextR3 = result.r3;
            nextR5 = result.r5;
            outputAddress = result.output + result.offset;
            outputFrames = result.frames;
            sourceIndex = result.source;
            ++compiled;
        } else if (mix::supported(node.constructor)) {
            mix::Result result;
            require(mix::process(node, r3 - 1, read, *writes, result) == mix::Status::applied,
                    "native mixer on original-selected work path rejected");
            nextR3 = result.r3;
            nextR5 = result.r5;
            ++mixed;
        } else {
            gates::Result result;
            require(gates::process(node, r3 - 1, r3, read, *writes, result) == gates::Status::applied,
                    "native gate on original-selected work path rejected");
            nextR3 = result.r3;
            nextR5 = result.r5;
            ++gated;
        }
        native->publish(*writes);
        std::cout << "source original_graph constructor=" << std::hex << node.constructor
                  << " R3=" << r3 << " R5=" << pc << " M6=" << ref.reg(Reg_M6)
                  << " SR=" << ref.reg(Reg_SR) << " next_R3=" << nextR3
                  << " next_R5=" << nextR5 << std::dec << std::endl;
        ref.runToDispatch(nextR5, nextR3);
        native->compare(ref);
        for (unsigned frame = 0; frame < outputFrames; ++frame)
            if (ref.get(MemArea_X, outputAddress + frame)) ++signal.at(sourceIndex);
        ++visited;
    }
    require(visited < manifest.nodeCount && compiled == 2 && mixed && gated && signal[0] && signal[1],
            "natural P565BA segment did not exercise mixed audible source paths");
    std::cout << "PASS original-selected P565BA segment: nodes=" << visited << " sources="
              << compiled << " mixers=" << mixed << " gates=" << gated
              << " classic_nonzero=" << signal[0] << " wave_nonzero=" << signal[1] << '\n';
}
#endif

void checkOriginalReturn(Reference& ref, PrimarySites* primary = nullptr) {
    ref.runTo(returnPc, primary);
    TReg5 sc;
    require(ref.dsp.readReg(Reg_SC, sc) && !sc.var && !ref.reg(Reg_SP),
            "original caller did not unwind");
    std::cout << "PASS uncut original completion through P5641A and P0F60" << '\n';
}

#ifdef VIRION_COMPILED_WORK_ENGINE
template<class Resource>
Resource loadResource(const char* path) {
    std::ifstream file(path, std::ios::binary);
    const std::vector<unsigned char> bytes{std::istreambuf_iterator<char>(file), {}};
    const auto parsed = Resource::parse(bytes.data(), bytes.size());
    require(bool(parsed), "invalid Engine control resource");
    return *parsed;
}

construction::Registers readCallerRegisters(Reference& ref) {
    construction::Registers registers;
    for (unsigned i = 0; i < 8; ++i) {
        registers.r[i] = ref.reg(EReg(Reg_R0 + i));
        registers.n[i] = ref.reg(EReg(Reg_N0 + i));
        registers.m[i] = ref.reg(EReg(Reg_M0 + i));
    }
    registers.x0 = ti2::source_bindings::stored(ref.reg(Reg_X0));
    registers.x1 = ti2::source_bindings::stored(ref.reg(Reg_X1));
    registers.y0 = ti2::source_bindings::stored(ref.reg(Reg_Y0));
    registers.y1 = ti2::source_bindings::stored(ref.reg(Reg_Y1));
    TReg56 accumulator;
    require(ref.dsp.readReg(Reg_A, accumulator), "invalid original caller A");
    registers.a = dsp_lab::sign_extend(accumulator.var, 56);
    require(ref.dsp.readReg(Reg_B, accumulator), "invalid original caller B");
    registers.b = dsp_lab::sign_extend(accumulator.var, 56);
    return registers;
}

std::unique_ptr<virion::Engine> makeEngine(char** files) {
    const auto primary = loadResource<ti2::primary_receivers::Resources>(files[0]);
    const auto metadata = loadResource<virion::ti2_control_receivers::Metadata>(files[1]);
    const auto lfo = loadResource<ti2::lfo_control::Resources>(files[2]);
    const auto envelope = loadResource<ti2::part_control::Resources>(files[3]);
    const auto noise = loadResource<ti2::noise_color::Resources>(files[4]);
    const auto matrix = loadResource<ti2::matrix_words::Resources>(files[5]);
    auto engine = std::make_unique<virion::Engine>();
    virion::VirusSingle carrier;
    carrier.parameters[0] = 12;
    require(engine->configureFreshTI2CanonicalControls({{primary, lfo, envelope}, noise},
                                                       metadata, voicePart, voiceExpanded,
                                                       carrier, &matrix),
            "Engine could not initialize actual resource interfaces");
    return engine;
}

void compareEngineWork(Reference& ref, const construction::Plan& plan,
                       source::LiveRecords records, char** files, unsigned entry,
                       bool dualWavetable = false) {
    auto engine=makeEngine(files);
    auto native = std::make_unique<NativeMemory>(ref);
    auto journal = std::make_unique<virion::Engine::TI2CanonicalControlJournal>();
    const auto read = [&](source::Space bank, unsigned address) -> std::optional<int> {
        if (address >= 0xc0000) return {};
        return native->read(bank, address);
    };
    const auto readCode = [&](unsigned address) -> std::optional<int> {
        if (address >= 0xc0000) return {};
        return address >= 0x20000 ? native->x[address] : native->p[address];
    };
    const auto advance = [](unsigned address, int increment, unsigned modifier) {
        return dsp_lab::runtime::advanceDsp56300Address24(
            address, increment, modifier, dsp_lab::runtime::AddressDirection::add);
    };
    auto input = readCallerRegisters(ref);
    std::vector<int> master;
    for (unsigned i = 0; i < records.words; ++i)
        master.push_back(ref.get(MemArea_X, records.master + i));
    std::array<unsigned, 2> phaseOffsets{};
    if (dualWavetable) {
        const auto& manifest = plan.graphs[1];
        for (unsigned i = 0; i < 2; ++i) {
            const auto& phase = manifest.nodes[manifest.sources[i].firstNode + 2];
            require(phase.constructor == 0x58f42, "dual Wavetable phase record missing");
            phaseOffsets[i] = phase.arguments + 7 - records.master;
        }
        require(phaseOffsets[0] != phaseOffsets[1], "dual Wavetable phases alias their records");
    }
    using Epoch = ti2::quality_owner::OscillatorCode;
    namespace work = ti2::canonical_work_voice_graph;
    auto joined = input;
    const auto result = engine->processTI2CanonicalRetainedWork(
        entry, plan, Epoch::ordinary, joined, read, readCode, *journal, advance);
    const auto mode = result ? "joined" : "staged";
    unsigned steps = 1, stores = 0;
    if (result) {
        stores = unsigned(journal->size());
        native->publish(*journal);
        input = joined;
    } else {
        using SupervisorStatus = ti2::canonical_program_supervisor::Status;
        if (result.status != SupervisorStatus::capacity)
            std::cerr << "joined Supervisor rejected status=" << unsigned(result.status)
                      << " endpoint=" << std::hex << result.endpoint << std::dec << '\n';
        require(result.status == SupervisorStatus::capacity && result.endpoint == 0xf60,
                "joined Engine work call failed before the known journal bound");
        require(journal->size() == 0 && joined.r == input.r && joined.n == input.n &&
                    joined.m == input.m && joined.a == input.a && joined.b == input.b,
                "failed joined call changed the initial context");
        std::cout << "source joined capacity preserved at P0F60; staged work uses its own journals"
                  << '\n';
        auto cursor = entry == workBodyPc ? work::Cursor{} : work::Cursor::forTransition(entry);
        work::Result next;
        unsigned compiled = 0;
        steps = 0;
        while (steps < 64 && !next.complete) {
            journal->clear();
            const auto status = engine->stepTI2CanonicalWorkVoiceGraph(
                cursor, Epoch::ordinary, input, read, readCode, *journal, next, advance, &plan);
            std::cout << "source staged " << steps << " status=" << unsigned(status)
                      << " nextEntry=" << std::hex << cursor.nextEntry << " R3=" << input.r[3]
                      << " R5=" << input.r[5] << std::dec << '\n';
            require(status == work::Status::applied, "staged Engine work did not advance");
            native->publish(*journal);
            stores += unsigned(journal->size());
            compiled += next.compiledSources;
            ++steps;
        }
        require(next.complete && compiled == 2, "staged Engine work did not run both sources and return");
    }
    PrimarySites primarySites;
    checkOriginalReturn(ref, &primarySites);
    const auto live = ref.bits(MemArea_X, liveCell);
    require(live != records.master && live &&
                (entry == workBodyPc ? live == records.live : live != records.live),
            "original live block has the wrong lifetime");
    for (unsigned i = 0; i < records.words; ++i)
        require(master[i] == ref.get(MemArea_X, records.master + i),
                "original processing changed the master graph");
    require(ref.reg(Reg_R3) == input.r[3] && ref.reg(Reg_R5) == input.r[5],
            "original and native complete work dispatch registers differ");
    native->compare(ref);
    if (dualWavetable) {
        require(primarySites.frontend && primarySites.advanced && !primarySites.ordinary,
                "dual Wavetable did not run original P72F/P566C6 with P430 bypass");
        for (unsigned offset : phaseOffsets)
            require(ref.get(MemArea_X, live + offset) != master.at(offset),
                    "dual Wavetable phase did not advance");
        unsigned nonzero = 0;
        for (unsigned i = 0; i < 512; ++i)
            if (ref.get(MemArea_Y, 0xc00 + i)) ++nonzero;
        require(nonzero != 0, "dual Wavetable mixer output is silent");
        std::cout << "PASS dual Wavetable original frontend P72F=" << primarySites.frontend
                  << " P566C6=" << primarySites.advanced << " P430=" << primarySites.ordinary
                  << " two_advanced_phases=2 nonzero_mixer_words=" << nonzero << '\n';
    }
    std::cout << "PASS complete Engine versus original call; entry=" << std::hex << entry
              << " live=" << live << " final_R3=" << input.r[3] << " final_R5=" << input.r[5]
              << std::dec << " mode=" << mode
              << " steps=" << steps << " stores=" << stores << " work_words=" << records.words
              << " exact_image_words=" << native->p.size() + native->x.size() + native->y.size() << '\n';
}

struct PrimaryTransmit {
    unsigned signalWords=0,waits=0,bridges=0,images=0,retirements=0;
};

PrimaryTransmit comparePrimaryTransmit(Reference& ref, NativeMemory& native,
                                      ti2::canonical_wait_epoch::Cursor output,unsigned readPosition,
                                      unsigned requestedWaits,bool finishEpoch,bool inspectNextInput,bool authoredRingMarker) {
    namespace wait=ti2::canonical_wait_esai;
    namespace fullBoard=ti2::canonical_board_prelude;
    using Port=wait::audio::port::Status;
    using Frame=wait::audio::port::TxFrame;
    using Journal=dsp_lab::runtime::FixedWriteJournal<int,unsigned,512>;
    auto& boardReference=*ref.dmaPort;
    auto& originalClock=boardReference.getEsaiClock();
    auto& originalX=boardReference.getEsai();
    auto& originalY=ref.serialY->getEsai();
    wait::audio::State<> board;
    wait::audio::Input input;
    input.serialInput.dma.prepared=true;
    input.serialInput.output={{{true,true},{true,true}}};
    input.digitalOutput={true,true};
    require(board.ports[0].prepareActualReset(wait::audio::port::Bank::x,false,true,false)==Port::applied&&
            board.ports[1].prepareActualReset(wait::audio::port::Bank::y,false,true,false)==Port::applied&&
            board.dax.prepareActualConstruction()==wait::audio::digital::Status::applied,
            "could not initialize the original-layout primary port");
    for(unsigned i=0;i<input.serialInput.dma.control.size();++i){
        const auto control=boardReference.getDMA().getDCR(i);
        require(!(control&0x800000u),"a DMA transfer is still active at the primary-port boundary");
        input.serialInput.dma.control[i]=ti2::source_bindings::stored(control);
    }

    std::array<std::optional<Frame>,2> transmitted;
    // This fixture has no ADC or peer source. The reference's default
    // ring-buffer callback would wait indefinitely for a host input packet.
    originalX.setReadRxCallback({});
    originalY.setReadRxCallback({});
    const auto capture=[&](unsigned port,std::uint64_t& index,const Esai::TxFrame& words){
        auto& frame=transmitted[port];
        require(!frame&&words.size()==port+2,"unexpected transmit geometry");
        frame.emplace();
        frame->count=port+2;
        for(unsigned slot=0;slot<frame->count;++slot)for(unsigned lane=0;lane<6;++lane)
            frame->slots[slot][lane]=ti2::source_bindings::stored(words[slot][lane]);
        ++index;
    };
    originalX.setWriteTxCallback([&](auto& index,const auto& words){capture(0,index,words);});
    originalY.setWriteTxCallback([&](auto& index,const auto& words){capture(1,index,words);});
    // Original 48 kHz Ti2 host clock and live ESAI transmitter geometry.
    // Leave the peer RX unattached in this one-board comparison.
    constexpr unsigned pctl=0xb40081, externalHz=12288000, sampleRate=144000;
    originalClock.setClockSource(EsaiClock::ClockSource::Cycles);
    originalClock.setExternalClockFrequency(externalHz);
    originalClock.setPCTL(pctl);
    originalClock.setSamplerate(sampleRate);
    originalClock.setEsaiDivider(&originalX,2);
    originalClock.setEsaiDivider(&originalY,0);
    originalX.writeTransmitClockControlRegister(0x040200);
    originalY.writeTransmitClockControlRegister(0xa00508);
    originalX.writeReceiveClockControlRegister(0x040200);
    originalX.writeReceiveControlRegister(0x007d01);
    require(board.ports[0].writeTCCR(0x040200)==Port::applied&&
            board.ports[1].writeTCCR(ti2::source_bindings::stored(0xa00508))==Port::applied&&
            board.ports[0].writeRCCR(0x040200)==Port::applied&&
            board.ports[0].writeRCR(0x007d01).status==Port::applied,"invalid primary slot configuration");
    const auto writeTCR=[&](unsigned bank,unsigned value,bool enabled){
        (bank?originalY:originalX).writeTransmitControlRegister(value);
        require(board.ports[bank].writeTCR(ti2::source_bindings::stored(value),enabled,input.serialInput.dma,
                                          input.serialInput.output[bank]).status==Port::applied,
                "invalid primary transmit configuration");
    };
    originalClock.setEnabled(true);
    // Start on the real first-slot TFS edge before arming the Y requests.
    // The single original wait can then traverse falling and rising edges
    // without an invented return to the next poll or an unowned IRQ there.
    writeTCR(0,0x007d1c,true);
    writeTCR(1,0x017903,true);
    writeTCR(1,0xd17903,true);
    ref.reg(Reg_SR,0);
    ref.reg(Reg_M7,0x1fff);
    ref.reg(Reg_N7,16);
    ref.reg(Reg_R7,readPosition);
    ref.put(MemArea_X,0x17,int(readPosition));
    native.put(source::Space::x,0x17,int(readPosition));
    output.registers.m[7]=0x1fff;
    output.registers.r[7]=readPosition;
    output.registers.n[7]=16;

    const auto counters=[&](){return wait::clock::Counters{ref.dsp.getInstructionCounter(),ref.dsp.getCycles(),true,false};};
    const auto initial=counters();
    wait::clock::Snapshot config;
    config.source=wait::clock::Source::cycles;
    config.externalHz=externalHz;config.pctl=pctl;config.samplerate=sampleRate;
    config.speedPercent=100;config.interfaceCount=2;
    config.interfaces[0].transmit=true;config.interfaces[0].tx.divider=2;
    config.interfaces[0].receive=true;config.interfaces[0].rx.divider=2;
    config.interfaces[1].transmit=true;
    config.enabled=config.prepared=config.phaseKnown=config.ratioKnown=true;
    config.instructionsPerCycle=32768;
    wait::serial::Mode mode{0,0,wait::serial::Processing::ordinary,false};
    require(board.serialClock.prepareActualRestart(config,initial)==wait::clock::Status::ready&&
            board.interrupts.prepareActual({initial.instructions,mode,true,true},nullptr,0,true)==wait::irq::Status::ready,
            "could not establish matching primary clocks and empty IRQ history");
    const auto period=board.serialClock.snapshot().period;
    require(period==462&&period==originalClock.getCyclesPerSample(),"48 kHz model-cycle period differs");
    boardReference.setExecCallback([](){return IPeripherals::MaxDelayCycles;});
    boardReference.resetDelayCycles(initial.instructions,period/2);

    std::unique_ptr<fullBoard::State<>> clockBoard;
    std::optional<fullBoard::timers::Owner> disabledTimerRegisters;
    const auto read=[&](source::Space space,unsigned address)->std::optional<int>{
        if(clockBoard&&space==source::Space::x&&address==fullBoard::hdi::hcr)
            return clockBoard->host.snapshot().control;
        if(disabledTimerRegisters&&space==source::Space::x){
            const auto value=disabledTimerRegisters->read(address);
            if(value)return ti2::source_bindings::stored(*value);
        }
        if(address>=native.x.size())return {};
        return native.read(space,address);
    };
    const auto code=[&](unsigned at)->std::optional<int>{
        if(at>=native.x.size())return {};
        return at<native.p.size()?native.p[at]:native.x[at];
    };
    Journal writes;
    PrimaryTransmit summary;
    unsigned masterVectors=0,primaryFrames=0,secondaryFrames=0;
    const auto compareTransmitted=[&](const wait::audio::Result& prelude){
        for(unsigned port=0;port<transmitted.size();++port){
            const auto& lane=prelude.serialResult.tx[port];
            const auto& frame=transmitted[port];
            require(lane.transmitFramePublished==frame.has_value(),"ESAI transmission event differs");
            if(!frame)continue;
            require(lane.frame.count==frame->count,"ESAI slot geometry differs");
            for(unsigned i=0;i<frame->count;++i){
                require(lane.frame.slots[i]==frame->slots[i],"ESAI transmit word differs");
                if(port==0)summary.signalWords+=lane.frame.slots[i][2]!=0;
            }
            ++(port==0?primaryFrames:secondaryFrames);
        }
    };
    auto nativeCount=initial;
    auto nativeDeadline=initial.instructions+period/2;
    const auto compareRegisters=[&](unsigned activePc=0){
        const auto actual=readCallerRegisters(ref);
        const auto& expected=output.registers;
        const bool exact=expected.r==actual.r&&expected.n==actual.n&&expected.m==actual.m&&
                expected.x0==actual.x0&&expected.x1==actual.x1&&expected.y0==actual.y0&&expected.y1==actual.y1&&
                expected.a==actual.a&&expected.b==actual.b;
        if(!exact&&activePc){
            std::cerr<<"tempo register mismatch pc="<<std::hex<<activePc
                     <<" A="<<expected.a<<'/'<<actual.a<<" B="<<expected.b<<'/'<<actual.b
                     <<" X0="<<expected.x0<<'/'<<actual.x0<<" X1="<<expected.x1<<'/'<<actual.x1
                     <<" Y0="<<expected.y0<<'/'<<actual.y0<<" Y1="<<expected.y1<<'/'<<actual.y1<<'\n';
            for(unsigned i=0;i<8;++i){
                if(expected.r[i]!=actual.r[i])std::cerr<<"R"<<i<<'='<<expected.r[i]<<'/'<<actual.r[i]<<'\n';
                if(expected.m[i]!=actual.m[i])std::cerr<<"M"<<i<<'='<<expected.m[i]<<'/'<<actual.m[i]<<'\n';
                if(expected.n[i]!=actual.n[i])std::cerr<<"N"<<i<<'='<<expected.n[i]<<'/'<<actual.n[i]<<'\n';
            }
            std::cerr<<std::dec;
        }
        require(exact,"primary wait bridge registers differ");
    };
    const auto publish=[&](){
        for(unsigned i=0;i<writes.size();++i){
            const auto& entry=*writes.at(i);
            const unsigned address=entry.address&0xffffffu;
            if(entry.address>>24==2){native.p.at(address)=entry.value;continue;}
            if(address<native.x.size())native.put(entry.address>>24?source::Space::y:source::Space::x,address,entry.value);
        }
        writes.clear();
    };
    struct Ordinary { unsigned pc,cycles,instructions=1; };
    const auto runOrdinary=[&](std::initializer_list<Ordinary> body){
        require(!board.interrupts.pendingCount()&&!board.interrupts.activeVector()&&
                !board.interrupts.samePreludeOrdinaryRequired(),"primary bridge has an unowned IRQ");
        for(const auto& instruction:body){
            const auto pc=unsigned(ref.dsp.getPC().var);
            if(pc!=instruction.pc||nativeCount.instructions>=nativeDeadline)
                std::cerr<<"bridge boundary pc="<<std::hex<<ref.dsp.getPC().var<<" expected="<<instruction.pc
                         <<std::dec<<" instructions="<<nativeCount.instructions<<" deadline="<<nativeDeadline<<'\n';
            require(pc==instruction.pc&&nativeCount.instructions<nativeDeadline&&
                    boardReference.getTargetClock()==nativeDeadline&&
                    ref.dsp.hasPendingInterrupts()==mode.prevented&&
                    ref.dsp.getProcessingMode()==(mode.prevented?DSP::DefaultPreventInterrupt:DSP::Default),
                    "primary bridge lacks an event-free CPU instruction boundary");
            ref.dsp.execInterpreter();
            mode.prevented=false;
            nativeCount.instructions+=instruction.instructions;
            nativeCount.cycles+=instruction.cycles;
            const auto actual=counters();
            require(actual.instructions==nativeCount.instructions&&actual.cycles==nativeCount.cycles&&
                    boardReference.getTargetClock()==nativeDeadline,"primary bridge clock differs");
        }
    };
    const auto knownInterval=[&](){
        require(nativeDeadline>=nativeCount.instructions,"primary sequence entered with a due peripheral");
        const bool pending=board.interrupts.pendingCount()||board.interrupts.activeVector()||
                           board.interrupts.samePreludeOrdinaryRequired();
        return wait::wait::BridgeInterval{nativeDeadline-nativeCount.instructions,true,pending};
    };
    const auto compareClockedSpan=[&](const auto& bridge,const auto& before){
        require(unsigned(ref.dsp.getPC().var)==bridge.continuation&&
                nativeCount.instructions-before.instructions==bridge.instructions&&
                nativeCount.cycles-before.cycles==bridge.cycles,
                "primary sequence selected a different continuation or CPU epoch");
    };
    // The first JSR is the fixture boundary. Later calls are reached only by
    // the original ring-meter branch without reseeding PC, ports or clocks.
    ref.dsp.setPC(0x5525d);
    output.phase=wait::wait::Phase::pollBegin5200A;
    for(unsigned visit=0;visit<requestedWaits;++visit){
        runOrdinary({{0x5525d,4}});
        require(ref.dsp.getPC().var==0x5200a,"primary wait did not enter the actual call");
        ti2::canonical_registers::ReturnStack stack;
        stack.size=ref.reg(Reg_SP);
        require(stack.size==2,"unexpected primary wait stack depth");
        stack.top[0]=ref.reg(Reg_SSH);
        stack.top[1]=returnPc;
        wait::Poll<Journal> poll;
        require(poll.begin(output,writes,stack,nativeCount,mode)==wait::Status::ready,"native primary wait rejected caller state");
        for(unsigned instruction=0;instruction<4096;++instruction){
            const auto count=counters();
            const unsigned previousPC=ref.dsp.getPC().var;
            require(boardReference.getTargetClock()==nativeDeadline,"primary wait entered a different audio epoch");
            const wait::Boundary boundary{nativeDeadline<=nativeCount.instructions,true,true,true};
            transmitted={};
            const auto result=poll.step(board,read,code,boundary,input,64);
            if(!result)std::cerr<<"primary wait status="<<unsigned(result.status)
                <<" audio="<<unsigned(result.prelude.status)
                <<" interrupt="<<unsigned(result.interrupt.handler.status)
                <<" pc="<<std::hex<<previousPC<<std::dec<<'\n';
            require(bool(result),"primary clock rejected the actual wait event");
            ref.dsp.execInterpreter();
            if(result.interrupt.handler.returnedRTI){
                masterVectors+=result.interrupt.handler.kind==wait::dispatch::body::Kind::yFrameMaster;
                for(unsigned i=0;unsigned(ref.dsp.getPC().var)!=previousPC;++i){
                    require(i<64,"original primary vector did not return");
                    ref.dsp.execInterpreter();
                }
            }
            const auto finished=counters();
            const auto measured=poll.counters();
            if(!measured||measured->instructions!=finished.instructions||measured->cycles!=finished.cycles)
                std::cerr<<"primary step clock mismatch pc="<<std::hex<<previousPC
                    <<" next="<<ref.dsp.getPC().var<<std::dec
                    <<" relative_instruction="<<count.instructions-initial.instructions
                    <<" native_deltas="<<(measured?measured->instructions-count.instructions:0)
                    <<'/'<<(measured?measured->cycles-count.cycles:0)
                    <<" original_deltas="<<finished.instructions-count.instructions<<'/'<<finished.cycles-count.cycles
                    <<" irq_kind="<<unsigned(result.interrupt.handler.kind)
                    <<" irq_rti="<<result.interrupt.handler.returnedRTI
                    <<" irq_fast="<<result.interrupt.handler.fast<<'\n';
            require(measured&&measured->instructions==finished.instructions&&measured->cycles==finished.cycles,
                    "primary wait instruction or model-cycle count differs");
            if(result.servicedAudio){
                nativeDeadline=nativeCount.instructions+result.prelude.audioDelayInstructions;
                if(nativeDeadline!=boardReference.getTargetClock())
                    std::cerr<<"primary deadline start="<<count.instructions
                        <<" elapsed_cycles="<<count.cycles-initial.cycles
                        <<" native_delay="<<result.prelude.audioDelayInstructions
                        <<" original_due="<<boardReference.getTargetClock()<<'\n';
            }
            require(nativeDeadline==boardReference.getTargetClock(),"primary audio deadline differs");
            nativeCount=*measured;
            compareTransmitted(result.prelude);
            if(result.status==wait::Status::returned)break;
        }
        require(ref.dsp.getPC().var==0x5525f&&poll.finish(output,writes),"primary wait did not return");
        mode=poll.session().mode();
        compareRegisters();
        publish();
        native.compare(ref);
        ++summary.waits;
        ++summary.images;
        if(visit+1==requestedWaits&&!finishEpoch)break;

        wait::wait::Cursor next;
        const bool aboveMargin=output.registers.r[7]>0x4bfe0;
        const auto before=nativeCount;
        const auto bridge=wait::wait::stepQuietBridge(output,read,writes,knownInterval(),next);
        require(bool(bridge),"native post-poll bridge rejected");
        runOrdinary({{0x5525f,1},{0x55260,3},{0x55262,1},{0x55263,4}});
        if(aboveMargin)runOrdinary({{0x55264,4},{0x52011,3},{0x55266,4}});
        runOrdinary({{0x55259,4},{0x55267,3},{0x55269,3},{0x5526b,1},{0x5526c,1},
                     {0x5526d,3},{0x5526f,3},{0x55271,1},{0x55272,3},{0x55274,1},
                     {0x55275,1},{0x55276,3},{0x55277,17,13},{0x55279,1},{0x5527a,3},
                     {0x5527c,1},{0x5527d,1},{0x5527e,1},{0x5527f,1},{0x55280,1},
                     {0x55281,3},{0x55283,3},{0x5525b,1},{0x5525c,4}});
        compareClockedSpan(bridge,before);
        output=next;
        compareRegisters();
        publish();
        native.compare(ref);
        ++summary.bridges;
        ++summary.images;
        if(visit+1<requestedWaits&&output.phase==wait::wait::Phase::pollBegin5200A)continue;
        require(finishEpoch&&output.phase==wait::wait::Phase::retire55253,
                "primary ring selected a continuation outside the declared fixture");
        const auto beforeRetirement=nativeCount;
        const auto retired=wait::wait::stepQuietRetirement(output,read,writes,knownInterval(),next);
        if(!retired)std::cerr<<"primary retirement rejected status="<<unsigned(retired.status)
            <<" prelude_in="<<nativeDeadline-nativeCount.instructions<<'\n';
        require(bool(retired),"native clocked retirement rejected");
        const auto descriptors=native.read(source::Space::y,0x55252);
        require(descriptors==2,"primary retirement fixture lost its two active rows");
        runOrdinary({{0x55253,4},{0x55293,3},{0x55295,3},{0x55297,1},{0x55298,35,15},{0x552ae,3},
                     {0x55254,4},{0x55284,3},{0x55286,3},{0x55288,3},{0x5528a,3},{0x5528c,1},
                     {0x5528d,1},{0x5528e,3},{0x55290,3},{0x55292,3},{0x55255,4}});
        compareClockedSpan(retired,beforeRetirement);
        require(next.phase==wait::wait::Phase::complete53840,"primary retirement missed the next producer PC");
        output=next;
        compareRegisters();
        publish();
        native.compare(ref);
        ++summary.retirements;
        ++summary.images;
        if(inspectNextInput){
            namespace sourceClock=ti2::canonical_source_clock_frame;
            TReg5 depth;
            require(ref.dsp.readReg(Reg_SC,depth)&&depth.var==1,"next producer input caller stack differs");
            const auto status=ref.reg(Reg_SR);
            const auto stackTop=ref.reg(Reg_SSH);
            const auto beforeInput=nativeCount;
            const auto interval=knownInterval();
            const sourceClock::InputCaller caller{status,unsigned(depth.var),true};
            const auto quiet=sourceClock::stepQuietInput(output.registers,read,writes,caller,interval);
            const auto runInputPrefix=[&](){
                runOrdinary({{0x53840,4},{0x5f236,3},{0x5f238,3},{0x5f23a,1},{0x5f23b,1},
                             {0x5f23c,1},{0x5f23d,3},{0x5f23f,4},{0x5f54d,3},{0x5f241,3},
                             {0x5f243,1},{0x5f244,4}});
            };
            if(quiet){
                runInputPrefix();
                runOrdinary({{0x101,3}});
                compareClockedSpan(quiet.timing,beforeInput);
                require(ref.reg(Reg_SR)==quiet.status&&ref.reg(Reg_SP)==1&&ref.reg(Reg_SSH)==stackTop,
                        "next producer input returned a different CPU context");
                publish();
                std::cout<<"PASS retained next producer quiet input continuation=53842 prelude_in="
                         <<interval.instructionsBeforePrelude<<'\n';
            }else if(!interval.interruptPending&&interval.instructionsBeforePrelude==12){
                require(quiet.timing.status==wait::wait::BridgeStatus::eventBoundary&&!writes.size(),
                        "atomic input did not preserve the due P101 boundary");
                ti2::canonical_registers::ReturnStack previousStack;
                previousStack.size=1;
                previousStack.top[0]=stackTop;
                sourceClock::InputTail tail;
                const auto prefix=sourceClock::stepInputToReturn(output.registers,read,writes,caller,
                                                               interval,previousStack,tail);
                require(bool(prefix),"next producer timed prefix could not reach the due RTS");
                runInputPrefix();
                compareClockedSpan(prefix.timing,beforeInput);
                require(ref.reg(Reg_SR)==tail.status&&ref.reg(Reg_SP)==tail.returns.size&&
                        ref.reg(Reg_SSH)==tail.returns.top[0]&&nativeCount.instructions==nativeDeadline&&
                        !ref.dsp.hasPendingInterrupts(),"P101 did not retain the due prelude and return frame");
                compareRegisters();
                publish();
                native.compare(ref);
                ++summary.images;

                const auto beforeReturn=nativeCount;
                const auto completion=sourceClock::stepInputReturn(tail,board,nativeCount,input,nativeDeadline,true);
                require(completion&&completion.servicedAudio,"due P101 audio prelude or RTS rejected");
                transmitted={};
                ref.dsp.execInterpreter();
                nativeCount.instructions+=completion.returned.timing.instructions;
                nativeCount.cycles+=completion.returned.timing.cycles;
                compareClockedSpan(completion.returned.timing,beforeReturn);
                const auto after=counters();
                nativeDeadline=beforeReturn.instructions+completion.prelude.audioDelayInstructions;
                require(nativeCount.instructions==after.instructions&&nativeCount.cycles==after.cycles&&
                        nativeDeadline==boardReference.getTargetClock()&&ref.reg(Reg_SR)==completion.returned.status&&
                        ref.reg(Reg_SP)==tail.returns.size&&ref.reg(Reg_SSH)==tail.returns.top[0],
                        "prelude or return changed the next producer's clock or stack context");
                compareTransmitted(completion.prelude);

                const auto pending=board.interrupts.pendingCount();
                const auto& queued=completion.prelude.serialResult.requests;
                const auto count=completion.prelude.serialResult.requestCount;
                require(pending==count+unsigned(completion.prelude.digitalResult.request!=0),
                        "P101 prelude publication count differs from its pending FIFO");
                for(unsigned i=0;i<pending;++i){
                    const auto request=board.interrupts.pendingAt(i);
                    const auto wanted=i<count?queued[i]:completion.prelude.digitalResult.request;
                    require(request&&request->vector==wanted&&request->eligibleAt==nativeCount.instructions&&
                            ref.dsp.hasPendingInterrupt(wanted),"P101 prelude published a different pending vector");
                }
                unsigned originalUnique=0;
                for(unsigned vector=0;vector<0x80;++vector)originalUnique+=ref.dsp.hasPendingInterrupt(vector);
                if(pending>1)
                    std::cerr<<"P101 original multiple pending vectors at P53842, oldest native="
                             <<std::hex<<board.interrupts.pendingAt(0)->vector<<std::dec<<'\n';
                require(pending==originalUnique&&pending<=1&&ref.dsp.hasPendingInterrupts()==bool(pending),
                        "P101 original pending order requires a separate original IRQ witness");
                std::cout<<"PASS retained next producer input continuation=53842 due_prelude=101 pending="
                         <<pending<<" vector="<<std::hex<<(pending?board.interrupts.pendingAt(0)->vector:0)
                         <<std::dec<<'\n';
            }else{
                require(quiet.timing.status==wait::wait::BridgeStatus::eventBoundary||
                        quiet.timing.status==wait::wait::BridgeStatus::unknownTiming,"invalid next producer input probe");
                require(!writes.size(),"next producer input rejection changed the journal");
                std::cout<<"Next producer requires its live event or input owner pc=53840 status="
                         <<unsigned(quiet.timing.status)<<" prelude_in="<<interval.instructionsBeforePrelude
                         <<" pending="<<interval.interruptPending<<" input="<<native.read(source::Space::x,0x5f158)
                         <<" callback="<<std::hex<<native.read(source::Space::x,0x5f54d)<<std::dec<<'\n';
            }
            compareRegisters();
            native.compare(ref);
            ++summary.images;
            if(unsigned(ref.dsp.getPC().var)==0x53842){
                namespace tempo=ti2::canonical_tempo_frame;
                const auto tempoStart=nativeCount;
                require(nativeDeadline-tempoStart.instructions==78&&
                        ref.reg(Reg_SP)==1&&!mode.prevented,"unqualified retained tempo caller");
                tempo::Cursor cursor;
                cursor.registers=output.registers;
                cursor.returns.size=1;
                cursor.returns.top[0]=ref.reg(Reg_SSH);
                cursor.counters=nativeCount;
                cursor.status=ref.reg(Reg_SR);
                const auto callerSavedStatus=ref.reg(Reg_SSL);
                unsigned preludes=0,tempoInterrupts=0;
                unsigned hostWakes=0;
                namespace midi=ti2::canonical_retained_midi_queue;
                const auto runTempoSpan=[&](unsigned terminal,tempo::End end=tempo::End::pulse,bool midiQueue=false){
                    const auto advance=[&](bool admitted){
                        const auto now=cursor.counters.instructions;
                        const auto quiet=nativeDeadline>now?nativeDeadline-now:0;
                        return midiQueue?midi::step(cursor,read,writes,admitted,code):
                                         tempo::step(cursor,read,writes,admitted,end,quiet,code);
                    };
                    const auto atEnd=[&](){
                        return cursor.pc==terminal||(end==tempo::End::globalControl&&cursor.pc==tempo::arpeggiatorService)||
                               (end==tempo::End::retainedProgram&&cursor.pc==tempo::outputPrepare)||
                               (end==tempo::End::schedule&&tempo::scheduleDispatch(cursor.pc));
                    };
                    unsigned retirements=0;
                    for(unsigned visit=0;!atEnd()&&visit<220;++visit){
                        const auto pc=cursor.pc;
                        const auto now=cursor.counters;
                        require(pc==unsigned(ref.dsp.getPC().var),"tempo boundary PC differs from original");
                        const wait::irq::Context context{now.instructions,mode,true,true};
                        const auto decision=board.interrupts.before(context);
                        bool fast=false;
                        const auto executeOrdinary=[&](){
                            if(pc==tempo::pendingReleaseGroup||pc==tempo::globalControllerLoop){
                                const auto groupInstructions=pc==tempo::pendingReleaseGroup?
                                    tempo::pendingReleaseGroupInstructions:tempo::globalControllerIdleInstructions;
                                require(!fast&&!board.interrupts.pendingCount()&&nativeDeadline>=cursor.counters.instructions&&
                                        nativeDeadline-cursor.counters.instructions>=groupInstructions,
                                        "counted tempo group crosses a board event");
                                const auto before=cursor.counters;
                                const auto writeCount=writes.size();
                                require(tempo::step(cursor,read,writes,true,end,groupInstructions-1)
                                        ==tempo::Status::eventBoundary&&cursor.pc==pc&&writes.size()==writeCount&&
                                        cursor.counters.instructions==before.instructions&&cursor.counters.cycles==before.cycles,
                                        "short board interval changed the retained counted group");
                                output.registers=cursor.registers;
                                compareRegisters();
                            }
                            ref.dsp.execInterpreter();
                        };
                        transmitted={};
                        if(decision.status==wait::irq::Status::admit){
                            require(ref.dsp.hasPendingInterrupt(decision.vector),"tempo pending vector differs from original");
                            const wait::dispatch::Caller tempoCaller{pc,cursor.status,true,true,true,true};
                            const auto irq=wait::audio::interrupt(board,cursor.registers,now,context,tempoCaller,read,code,writes,64);
                            if(irq.status!=wait::dispatch::Status::applied)
                                std::cerr<<"tempo IRQ vector="<<std::hex<<decision.vector<<" pc="<<pc<<std::dec
                                         <<" native-status="<<unsigned(irq.status)
                                         <<" handler-status="<<unsigned(irq.handler.status)<<'\n';
                            require(irq.status==wait::dispatch::Status::applied,"tempo IRQ requires a different handler");
                            cursor.counters=irq.counters;
                            cursor.status=irq.handler.returnedStatus;
                            mode=irq.context.mode;
                            fast=irq.handler.fast;
                            ++tempoInterrupts;
                            require(!fast||(pc!=tempo::pendingReleaseGroup&&pc!=tempo::globalControllerLoop),
                                    "counted tempo group requires the original fast IRQ continuation");
                            ref.dsp.execInterpreter();
                            if(!fast){
                                for(unsigned i=0;unsigned(ref.dsp.getPC().var)!=pc;++i){
                                    require(i<64,"tempo IRQ did not return to its interrupted instruction");
                                    ref.dsp.execInterpreter();
                                }
                                const auto after=counters();
                                require(after.instructions==cursor.counters.instructions&&after.cycles==cursor.counters.cycles&&
                                        cursor.status==ref.reg(Reg_SR)&&cursor.returns.size==ref.reg(Reg_SP),
                                        "tempo IRQ return differs from original");
                                output.registers=cursor.registers;
                                compareRegisters();
                                publish();
                                native.compare(ref);
                                ++summary.images;
                                continue;
                            }
                            publish();
                        }else if(decision.executePeripherals&&now.instructions>=nativeDeadline){
                            const auto beforeWrites=writes.size();
                            require(advance(false)==tempo::Status::eventBoundary&&
                                    cursor.pc==pc&&cursor.counters.instructions==now.instructions&&
                                    writes.size()==beforeWrites,"unadmitted tempo step changed state");
                            if(!preludes)require(pc==0x53f34&&now.instructions-tempoStart.instructions==83&&
                                                 now.cycles-tempoStart.cycles==154,"tempo repeat split at the device deadline");
                            if(clockBoard){
                                clockBoard->audio=board;
                                const auto prelude=fullBoard::service(*clockBoard,now,context,input,writes);
                                if(!prelude)std::cerr<<"tempo peripheral failure at "<<std::hex<<pc<<std::dec
                                    <<" board="<<unsigned(prelude.status)<<" audio="<<unsigned(prelude.audio.status)
                                    <<" HDI="<<unsigned(prelude.host.status)<<" counters="<<now.instructions
                                    <<" deadline="<<nativeDeadline<<'\n';
                                require(bool(prelude),"tempo board/HDI prelude rejected");
                                require(!prelude.host.vector,"unqualified HDI interrupt in retained clock fixture");
                                board=clockBoard->audio;
                                nativeDeadline=prelude.nextVisitAt;
                                executeOrdinary();
                                compareTransmitted(prelude.audio);
                            }else{
                                const auto prelude=wait::audio::service(board,now,context,input);
                                require(bool(prelude),"tempo audio prelude rejected");
                                nativeDeadline=now.instructions+prelude.audioDelayInstructions;
                                executeOrdinary();
                                compareTransmitted(prelude);
                            }
                            ++preludes;
                        }else{
                            require(decision.executePeripherals||decision.status==wait::irq::Status::prevented,
                                    "tempo board prelude rejected");
                            executeOrdinary();
                        }
                        const auto step=advance(true);
                        if(step!=tempo::Status::applied&&step!=tempo::Status::complete)
                            std::cerr<<"tempo step rejected at "<<std::hex<<pc<<std::dec
                                     <<" status="<<unsigned(step)<<'\n';
                        require(step==tempo::Status::applied||step==tempo::Status::complete,"native tempo step rejected");
                        for(unsigned i=0;i<writes.size();++i){
                            const auto& word=*writes.at(i);
                            if(word.address==fullBoard::hdi::hcr){
                                require(bool(clockBoard),"tempo HCR write without host owner");
                                const auto access=clockBoard->host.write(source::Space::x,word.address,word.value,
                                                                         now.instructions);
                                require(access.status==fullBoard::hdi::Status::applied&&access.wakeAt&&
                                        *access.wakeAt==now.instructions&&
                                        unsigned(word.value)==boardReference.getHDI08().readControlRegister(),
                                        "tempo HCR write differs from original");
                                nativeDeadline=std::min(nativeDeadline,*access.wakeAt);
                                ++hostWakes;
                            }else if(word.address==tempo::lfoTimerControl){
                                require(disabledTimerRegisters&&disabledTimerRegisters->write(word.address,
                                        unsigned(word.value)&0xffffffu,now.instructions)==fullBoard::timers::Status::applied&&
                                        disabledTimerRegisters->read(word.address)==boardReference.read(word.address,Nop),
                                        "LFO timer register write differs from original");
                            }else{
                                const auto bank=word.address>>24;
                                const auto area=bank==2?MemArea_P:bank==1?MemArea_Y:MemArea_X;
                                require(ref.get(area,word.address&0xffffffu)==word.value,"tempo RAM store differs");
                            }
                        }
                        mode.mask=(cursor.status>>8)&3u;
                        mode.arithmetic=cursor.status&0x326c00u;
                        if(fast){
                            require(board.interrupts.completeFastOrdinary({cursor.counters.instructions,mode,true,true})
                                    ==wait::irq::Status::ready,"tempo fast IRQ did not complete its ordinary instruction");
                        }else{
                            mode.prevented=false;
                        }
                        ++retirements;
                        const auto actual=counters();
                        if(cursor.pc!=unsigned(ref.dsp.getPC().var)||cursor.status!=ref.reg(Reg_SR)||
                           cursor.counters.instructions!=actual.instructions||cursor.counters.cycles!=actual.cycles)
                            std::cerr<<"tempo at "<<std::hex<<pc<<" continuations="<<cursor.pc<<'/'<<ref.dsp.getPC().var
                                     <<" status="<<cursor.status<<'/'<<ref.reg(Reg_SR)<<std::dec
                                     <<" cycles="<<cursor.counters.cycles<<'/'<<actual.cycles<<'\n';
                        require(cursor.pc==unsigned(ref.dsp.getPC().var)&&cursor.status==ref.reg(Reg_SR)&&
                                cursor.counters.instructions==actual.instructions&&cursor.counters.cycles==actual.cycles&&
                                boardReference.getTargetClock()==nativeDeadline&&
                                cursor.returns.size==ref.reg(Reg_SP)&&cursor.returns.top[0]==ref.reg(Reg_SSH)&&
                                cursor.savedStatus().value_or(callerSavedStatus)==ref.reg(Reg_SSL),
                                "tempo retirement differs from original");
                        output.registers=cursor.registers;
                        compareRegisters(pc);
                        publish();
                    }
                    require(atEnd()&&
                            !ref.dsp.hasPendingInterrupts()&&!board.interrupts.pendingCount(),
                            "tempo return requires a different board or IRQ owner");
                    nativeCount=cursor.counters;
                    native.compare(ref);
                    ++summary.images;
                    return retirements;
                };
                const auto retirements=runTempoSpan(tempo::terminal);
                require(preludes==1&&retirements==62,"tempo return did not preserve the retained live deadline");
                std::cout<<"PASS retained tempo service pc=53107 prelude=53f34 due_instruction=78"
                         <<" service_instruction=83 service_cycle=154 retired="<<retirements
                         <<" total_instructions="<<nativeCount.instructions-tempoStart.instructions
                         <<" model_cycles="<<nativeCount.cycles-tempoStart.cycles<<'\n';
                namespace publication=ti2::canonical_tempo_publication;
                publication::Cursor publishing{cursor.registers,cursor.returns,cursor.status,cursor.pc,
                                                ref.reg(Reg_LC)==0};
                const auto beforePublication=nativeCount;
                const auto published=publication::stepQuiet(publishing,read,code,writes,knownInterval());
                require(bool(published),"native retained tempo publication rejected the live history");
                runOrdinary({{0x53107,4},{0x5311c,3},{0x5311e,3},{0x53120,3},{0x53122,3},{0x53124,3},
                             {0x53126,1},{0x53127,1},{0x53128,1},{0x53129,1},{0x5312a,3},{0x5312c,3},
                             {0x5312e,1},{0x5312f,1},{0x53130,1},{0x53131,1},{0x53132,3},{0x53134,3},
                             {0x53136,3},{0x53138,4},{0x50eeb,3}});
                compareClockedSpan(published,beforePublication);
                require(ref.reg(Reg_SR)==publishing.status&&ref.reg(Reg_SP)==publishing.returns.size&&
                        ref.reg(Reg_SSH)==publishing.returns.top[0]&&ref.reg(Reg_SSL)==cursor.outerStatus,
                        "retained publication returned different call state");
                cursor={publishing.registers,publishing.returns,nativeCount,publishing.status,publishing.pc,
                        cursor.outerStatus,{}};
                output.registers=cursor.registers;
                compareRegisters();
                publish();
                native.compare(ref);
                ++summary.images;
                std::cout<<"PASS retained tempo publication pc=53109 words=5 instructions="
                         <<published.instructions<<" cycles="<<published.cycles<<'\n';
                const auto pulseRetired=runTempoSpan(tempo::pulseTerminal);
                require(preludes==2,"retained pulse did not visit its due board prelude");
                std::cout<<"PASS retained pulse service pc=5310b retirements="<<pulseRetired
                         <<" pulse="<<native.read(source::Space::x,0xb54)
                         <<" admitted_irqs="<<tempoInterrupts<<'\n';
                clockBoard=std::make_unique<fullBoard::State<>>();
                fullBoard::hdi::Snapshot host;
                host.prepared=true;
                host.control=ti2::source_bindings::stored(boardReference.read(fullBoard::hdi::hcr,Nop));
                host.status=ti2::source_bindings::stored(boardReference.read(fullBoard::hdi::hsr,Nop));
                host.portControl=ti2::source_bindings::stored(boardReference.read(fullBoard::hdi::hpcr,Nop));
                host.direction=ti2::source_bindings::stored(boardReference.read(fullBoard::hdi::hddr,Nop));
                host.data=ti2::source_bindings::stored(boardReference.read(fullBoard::hdi::hdr,Nop));
                const auto peripheralWord=[&](unsigned address){
                    return ti2::source_bindings::stored(boardReference.read(address,Nop));
                };
                require(host.control==0&&host.status==2&&host.portControl==0&&
                        clockBoard->host.prepareActual(host,nullptr,0,nullptr,0)==fullBoard::hdi::Status::applied&&
                        clockBoard->dmaClock.reset(nativeCount.instructions)&&
                        clockBoard->dma0.prepareActualDisabled(input.serialInput.dma.control[0],peripheralWord(0xffffef),
                                                             peripheralWord(0xffffee),peripheralWord(0xffffed),false),
                        "retained clock requires a different initial HDI/DMA owner");
                const auto beforeTail=nativeCount;
                const auto beforeA=native.read(source::Space::y,0x4a);
                const auto beforeB=native.read(source::Space::y,0x4b);
                const auto tailRetired=runTempoSpan(tempo::clockTerminal,tempo::End::clock);
                require(hostWakes==3,"musical clock indicator did not use all three real host wakes");
                std::cout<<"PASS retained clock frame pc=53844 tail_retirements="<<tailRetired
                         <<" instructions="<<nativeCount.instructions-beforeTail.instructions
                         <<" cycles="<<nativeCount.cycles-beforeTail.cycles
                         <<" host_wakes="<<hostWakes<<" preludes="<<preludes
                         <<" irqs="<<tempoInterrupts<<" y4a_before="<<beforeA<<" y4b_before="<<beforeB
                         <<" y4a_after="<<native.read(source::Space::y,0x4a)
                         <<" y4b_after="<<native.read(source::Space::y,0x4b)<<'\n';
                const auto beforeMarker=nativeCount;
                const auto markerStartStatus=cursor.status;
                const auto markerStartLoop=ref.reg(Reg_LA);
                auto shortMarkerInterval=knownInterval();
                shortMarkerInterval.instructionsBeforePrelude=12;
                const auto deferred=sourceClock::stepQuietRingMarker(output.registers,read,writes,markerStartStatus,
                                                                      cursor.returns,shortMarkerInterval);
                require(!deferred&&deferred.timing.status==wait::wait::BridgeStatus::eventBoundary&&!writes.size(),
                        "short board interval changed the ring marker");
                compareRegisters();
                const auto marker=sourceClock::stepQuietRingMarker(output.registers,read,writes,markerStartStatus,
                                                                    cursor.returns,knownInterval());
                require(marker&&marker.timing.continuation==0x53e91&&writes.size()==1,
                        "native ring marker scan entry rejected the live history");
                runOrdinary({{0x53844,4},{0x53c6f,3},{0x53c71,3},{0x53c73,1},{0x53c74,5},
                             {0x53e85,3},{0x53e87,3},{0x53e89,3},{0x53e8b,1},{0x53e8c,4},
                             {0x53e8d,3},{0x53e8f,1},{0x53e90,1}});
                compareClockedSpan(marker.timing,beforeMarker);
                require(ref.reg(Reg_SR)==marker.status&&ref.reg(Reg_SP)==marker.returns.size&&
                        ref.reg(Reg_SSH)==marker.returns.top[0]&&marker.savedStatus==ref.reg(Reg_SSL)&&
                        ref.reg(Reg_LA)==markerStartLoop&&ref.reg(Reg_LC)==0&&
                        native.read(source::Space::y,0x4a)==ref.get(MemArea_Y,0x4a)&&
                        native.read(source::Space::y,0x4b)==ref.get(MemArea_Y,0x4b),
                        "ring marker scan entry changed the clock return frame or phase");
                compareRegisters();
                publish();
                native.compare(ref);
                ++summary.images;
                std::cout<<"PASS retained ring marker entry pc=53e91 instructions="<<marker.timing.instructions
                         <<" cycles="<<marker.timing.cycles
                         <<" prelude_in="<<nativeDeadline-nativeCount.instructions
                         <<" continuation="<<std::hex<<marker.returns.top[0]<<std::dec<<'\n';

                namespace scan=ti2::canonical_ring_marker_scan;
                scan::Cursor search{output.registers,nativeCount,marker.returns,
                                    {ref.reg(Reg_LA),ref.reg(Reg_LC),{}},marker.status,
                                    scan::entry,marker.savedStatus};
                constexpr unsigned controlSlot=23;
                if(authoredRingMarker){
                    // Directed peer sync evidence. Preserve the stock DO bound,
                    // all clocks and the random state from the same prefix.
                    const auto address=scan::firstSlot+controlSlot*scan::slotStride;
                    const auto value=ti2::source_bindings::stored(0xedc987);
                    native.put(source::Space::y,address,value);
                    ref.put(MemArea_Y,address,value);
                }
                struct CountedEvidence {unsigned preludes,interrupts,tx;};
                const auto runCounted=[&](auto& search,unsigned terminal,unsigned nativeBudget,unsigned originalBudget,
                                          auto trackedRegister,unsigned trackedIndex,auto savedStatus,
                                          auto terminalSavedStatus,auto retire){
                    struct TxObservation {
                        unsigned port=0;
                        std::uint64_t instructions=0;
                        Frame frame{};
                    };
                    using Prelude=std::array<std::uint64_t,11>;
                    auto tx=std::make_unique<std::array<TxObservation,128>>();
                    auto preludesSeen=std::make_unique<std::array<Prelude,512>>();
                    unsigned txCount=0,preludeCount=0;
                    bool overflow=false;
                    const auto collect=[&](unsigned port,std::uint64_t& index,const Esai::TxFrame& words){
                        if(txCount==tx->size()||words.size()>Frame{}.slots.size())overflow=true;
                        else {
                            auto& observation=(*tx)[txCount++];
                            observation.port=port;
                            observation.instructions=ref.dsp.getInstructionCounter();
                            observation.frame.count=unsigned(words.size());
                            for(unsigned slot=0;slot<observation.frame.count;++slot)
                                for(unsigned lane=0;lane<6;++lane)
                                    observation.frame.slots[slot][lane]=ti2::source_bindings::stored(words[slot][lane]);
                        }
                        ++index;
                    };
                    originalX.setWriteTxCallback([&](auto& index,const auto& words){collect(0,index,words);});
                    originalY.setWriteTxCallback([&](auto& index,const auto& words){collect(1,index,words);});
                    boardReference.setExecCallback([&](){
                        if(preludeCount==preludesSeen->size())overflow=true;
                        else (*preludesSeen)[preludeCount++]={ref.dsp.getInstructionCounter(),ref.dsp.getCycles(),
                            unsigned(ref.dsp.getPC().var),ref.reg(Reg_SR),ref.reg(trackedRegister),ref.reg(Reg_LA),ref.reg(Reg_LC),
                            ref.reg(Reg_SP),ref.reg(Reg_SSH),ref.reg(Reg_SSL),boardReference.getTargetClock()};
                        return IPeripherals::MaxDelayCycles;
                    });
                    for(unsigned visit=0;visit<originalBudget&&unsigned(ref.dsp.getPC().var)!=terminal;++visit)
                        ref.dsp.execInterpreter();
                    originalX.setWriteTxCallback([&](auto& index,const auto& words){capture(0,index,words);});
                    originalY.setWriteTxCallback([&](auto& index,const auto& words){capture(1,index,words);});
                    boardReference.setExecCallback([](){return IPeripherals::MaxDelayCycles;});
                    require(!overflow&&unsigned(ref.dsp.getPC().var)==terminal,
                            "original counted span did not return within the frozen bounds");
                    unsigned scannedTx=0,scannedPreludes=0,scannedInterrupts=0;
                    for(unsigned visit=0;visit<nativeBudget&&search.pc!=terminal;++visit){
                        const auto now=search.counters;
                        const wait::irq::Context context{now.instructions,mode,true,true};
                        const auto decision=board.interrupts.before(context);
                        bool fast=false;
                        if(decision.status==wait::irq::Status::admit){
                            const wait::dispatch::Caller scanCaller{search.pc,search.status,true,true,true,true};
                            const auto irq=wait::audio::interrupt(board,search.registers,now,context,scanCaller,read,code,writes,64);
                            require(irq.status==wait::dispatch::Status::applied,"counted span IRQ rejected");
                            search.counters=irq.counters;
                            search.status=irq.handler.returnedStatus;
                            mode=irq.context.mode;
                            fast=irq.handler.fast;
                            ++scannedInterrupts;
                            publish();
                            if(!fast)continue;
                        }else if(decision.executePeripherals&&now.instructions>=nativeDeadline){
                            const auto saved=savedStatus(search);
                            const Prelude observed{now.instructions,now.cycles,search.pc,search.status,search.registers.r[trackedIndex],
                                search.loop.address,search.loop.count,search.returns.size,search.returns.top[0],saved,nativeDeadline};
                            if(scannedPreludes>=preludeCount||observed!=(*preludesSeen)[scannedPreludes]){
                                std::cerr<<"counted-span prelude "<<scannedPreludes<<" mismatched observed/original";
                                for(unsigned i=0;scannedPreludes<preludeCount&&i<observed.size();++i)
                                    std::cerr<<' '<<std::hex<<observed[i]<<'/'<<(*preludesSeen)[scannedPreludes][i];
                                std::cerr<<std::dec<<'\n';
                            }
                            require(scannedPreludes<preludeCount&&observed==(*preludesSeen)[scannedPreludes++],
                                    "counted span reached a different original board prelude");
                            clockBoard->audio=board;
                            const auto serviced=fullBoard::service(*clockBoard,now,context,input,writes);
                            require(serviced&&!serviced.host.vector,"counted span board prelude rejected");
                            board=clockBoard->audio;
                            nativeDeadline=serviced.nextVisitAt;
                            for(unsigned port=0;port<2;++port){
                                const auto& lane=serviced.audio.serialResult.tx[port];
                                if(!lane.transmitFramePublished)continue;
                                require(scannedTx<txCount,"unexpected native counted span TX frame");
                                const auto& original=(*tx)[scannedTx++];
                                require(port==original.port&&now.instructions==original.instructions&&
                                        lane.frame.count==original.frame.count,"counted span TX chronology differs");
                                for(unsigned slot=0;slot<lane.frame.count;++slot)
                                    require(lane.frame.slots[slot]==original.frame.slots[slot],"counted span TX content differs");
                            }
                            publish();
                        }else{
                            require(decision.executePeripherals||decision.status==wait::irq::Status::prevented,
                                    "counted span ordinary instruction lacks board admission");
                        }
                        require(retire(search),"counted-span ordinary instruction rejected");
                        mode.mask=(search.status>>8)&3u;
                        mode.arithmetic=search.status&0x326c00u;
                        if(fast){
                            require(board.interrupts.completeFastOrdinary({search.counters.instructions,mode,true,true})
                                    ==wait::irq::Status::ready,"counted span fast IRQ left its instruction unretired");
                        }else mode.prevented=false;
                        publish();
                    }
                    const auto actual=counters();
                    if(search.counters.instructions!=actual.instructions||search.counters.cycles!=actual.cycles)
                        std::cerr<<"counted-span terminal "<<std::hex<<terminal<<std::dec
                                 <<" counters "<<search.counters.instructions<<'/'<<actual.instructions<<" instructions, "
                                 <<search.counters.cycles<<'/'<<actual.cycles<<" cycles\n";
                    require(search.pc==terminal&&search.counters.instructions==actual.instructions&&
                            search.counters.cycles==actual.cycles&&scannedPreludes==preludeCount&&scannedTx==txCount&&
                            nativeDeadline==boardReference.getTargetClock()&&search.status==ref.reg(Reg_SR)&&
                            search.returns.size==ref.reg(Reg_SP)&&search.returns.top[0]==ref.reg(Reg_SSH)&&
                            terminalSavedStatus(search)==ref.reg(Reg_SSL)&&search.loop.address==ref.reg(Reg_LA)&&search.loop.count==ref.reg(Reg_LC),
                            "counted span returned with different CPU, register stack or timeline state");
                    unsigned pending=0;
                    for(unsigned vector=0;vector<0x80;++vector)pending+=ref.dsp.hasPendingInterrupt(vector);
                    require(pending==board.interrupts.pendingCount(),"counted span returned with different pending interrupts");
                    for(unsigned i=0;i<pending;++i)
                        require(ref.dsp.hasPendingInterrupt(board.interrupts.pendingAt(i)->vector),"counted span pending vector differs");
                    return CountedEvidence{scannedPreludes,scannedInterrupts,scannedTx};
                };
                const auto scanBegan=nativeCount;
                const auto phaseA=native.read(source::Space::y,0x4a);
                const auto phaseB=native.read(source::Space::y,0x4b);
                const auto ringEvidence=runCounted(search,scan::terminal,4096,32,Reg_R0,0,
                    [](const auto& state){return state.loop.saved?state.loop.saved->status:*state.callStatus;},
                    [&](const auto&){return callerSavedStatus;},[&](auto& state){
                        const auto status=scan::step(state,read,writes,true);
                        return status==scan::Status::applied||status==scan::Status::complete;
                    });
                const auto scannedPreludes=ringEvidence.preludes;
                const auto scannedInterrupts=ringEvidence.interrupts;
                const auto scannedTx=ringEvidence.tx;
                require((authoredRingMarker?search.found&&search.iterations==controlSlot+1:search.iterations==scan::slotCount)&&
                        scannedPreludes&&scannedTx&&scannedInterrupts,"ring scan did not exercise its declared control");
                output.registers=search.registers;
                nativeCount=search.counters;
                compareRegisters(scan::terminal);
                native.compare(ref);
                require(native.read(source::Space::y,0x4a)==phaseA&&native.read(source::Space::y,0x4b)==phaseB,
                        "ring scan changed the retained source random history");
                ++summary.images;
                std::cout<<"PASS retained ring marker scan pc=53846 authored="<<authoredRingMarker
                         <<" iterations="<<search.iterations<<" found="<<search.found
                         <<" preludes="<<scannedPreludes<<" interrupts="<<scannedInterrupts<<" TX="<<scannedTx
                         <<" instructions="<<nativeCount.instructions-scanBegan.instructions
                         <<" cycles="<<nativeCount.cycles-scanBegan.cycles
                         <<" next_midi_service="<<std::hex<<ref.bits(MemArea_X,0x5595e)<<std::dec<<'\n';

                if(!authoredRingMarker){
                    const auto midiBegan=nativeCount;
                    const auto midiPreludes=preludes;
                    const auto midiInterrupts=tempoInterrupts;
                    require(ref.bits(MemArea_X,0x5595e)==midi::returnBody&&
                            ref.bits(MemArea_X,0x482c2)==0x522be,
                            "untouched MIDI receiver entries do not match the declared idle contract");
                    cursor={search.registers,search.returns,search.counters,search.status,search.pc,{},{},{},0};
                    const auto midiRetirements=runTempoSpan(midi::globalEntry,tempo::End::clock,true);
                    require(native.read(source::Space::y,0x4a)==phaseA&&native.read(source::Space::y,0x4b)==phaseB,
                            "retained MIDI services changed the random phase history");
                    require(cursor.returns.size==search.returns.size+1&&cursor.returns.top[0]==0x5384d,
                            "retained global caller did not publish its authentic return frame");
                    std::cout<<"PASS retained MIDI queue/panel receive pc=5630a retirements="<<midiRetirements
                             <<" instructions="<<nativeCount.instructions-midiBegan.instructions
                             <<" cycles="<<nativeCount.cycles-midiBegan.cycles
                             <<" preludes="<<preludes-midiPreludes
                             <<" interrupts="<<tempoInterrupts-midiInterrupts<<'\n';
                    const auto globalBegan=nativeCount;
                    const auto globalPreludes=preludes;
                    const auto globalInterrupts=tempoInterrupts;
                    const auto globalRetirements=runTempoSpan(tempo::arpeggiatorPartEntry,tempo::End::globalControl);
                    require(native.read(source::Space::y,0x4a)==phaseA&&native.read(source::Space::y,0x4b)==phaseB,
                            "retained global program selection changed shared phase history");
                    require(cursor.returns.size==search.returns.size+3&&cursor.returns.top[0]==0x560ce&&
                            cursor.returns.top[1]==0x56330&&cursor.returns.top[2]==0x5384d,
                            "retained arpeggiator part caller did not publish its original return frames");
                    std::cout<<"PASS retained selected-program callback and program walk pc=257 retirements="<<globalRetirements
                             <<" instructions="<<nativeCount.instructions-globalBegan.instructions
                             <<" cycles="<<nativeCount.cycles-globalBegan.cycles
                             <<" preludes="<<preludes-globalPreludes
                             <<" interrupts="<<tempoInterrupts-globalInterrupts<<'\n';
                    const auto partBegan=nativeCount;
                    namespace part=ti2::canonical_part_context;
                    auto aggregatePart=cursor.registers;
                    Journal aggregateWrites;
                    require(part::process(part::Entry::part257,aggregatePart,read,aggregateWrites)==part::Status::applied,
                            "existing part resolver rejected the live entry");
                    const auto partRetirements=runTempoSpan(tempo::arpeggiatorPartReturn,tempo::End::globalControl);
                    require(cursor.registers.r[1]==aggregatePart.r[1]&&cursor.registers.r[4]==aggregatePart.r[4]&&
                            cursor.registers.n[4]==aggregatePart.n[4]&&cursor.registers.b==aggregatePart.b&&
                            aggregateWrites.size()==2,"timed and aggregate part resolution differ");
                    for(unsigned i=0;i<aggregateWrites.size();++i){
                        const auto& record=*aggregateWrites.at(i);
                        require(record.address==i*0x1000000u&&
                                native.read(i?source::Space::y:source::Space::x,0)==record.value,
                                "timed and aggregate part resolution publish different scratch words");
                    }
                    const auto partInstructions=nativeCount.instructions-partBegan.instructions;
                    const auto partCycles=nativeCount.cycles-partBegan.cycles;
                    const auto callbackBegan=nativeCount;
                    const auto callbackPreludes=preludes;
                    const auto callbackInterrupts=tempoInterrupts;
                    const auto callbackRetirements=runTempoSpan(tempo::pendingReleaseEntry,tempo::End::globalControl);
                    const bool activeArpeggio=cursor.pc==tempo::arpeggiatorService;
                    require(cursor.returns.size==search.returns.size+(activeArpeggio?3u:2u)&&
                            cursor.returns.top[0]==(activeArpeggio?0x560d5u:0x56332u)&&
                            cursor.returns.top[1]==(activeArpeggio?0x56330u:0x5384du)&&
                            (!activeArpeggio||cursor.returns.top[2]==0x5384d)&&
                            native.read(source::Space::y,0x4a)==phaseA&&native.read(source::Space::y,0x4b)==phaseB,
                            "timed part dispatch lost its live frames or random phase");
                    std::cout<<"PASS retained part resolution callback="<<std::hex<<cursor.pc<<std::dec
                             <<" part_retirements="<<partRetirements<<" part_instructions="<<partInstructions
                             <<" part_cycles="<<partCycles<<" callback_retirements="<<callbackRetirements
                             <<" callback_instructions="<<nativeCount.instructions-callbackBegan.instructions
                             <<" callback_cycles="<<nativeCount.cycles-callbackBegan.cycles
                             <<" preludes="<<preludes-callbackPreludes<<" interrupts="<<tempoInterrupts-callbackInterrupts<<'\n';
                    require(!activeArpeggio,"untouched stream selected the active ARP continuation");
                    const auto highWater=ref.get(MemArea_X,0x49236);
                    const auto deferredPart=ref.get(MemArea_X,0x4923c);
                    const auto slotAddress=dsp_lab::runtime::advanceDsp56300Address24(
                        0x50,0x2c,cursor.registers.m[0],dsp_lab::runtime::AddressDirection::add);
                    require(slotAddress.has_value(),"missing retained release slot addressing");
                    const auto slotTag=ref.get(MemArea_Y,*slotAddress);
                    std::cout<<"retained pending release high_water="<<highWater<<" deferred_part="<<deferredPart
                             <<" slot_address="<<std::hex<<*slotAddress<<" slot_tag="<<(unsigned(slotTag)&0xffffffu)
                             <<std::dec<<'\n';
                    require(highWater==1&&deferredPart==0&&slotTag!=-0x10000,
                            "actual retained pending release requires a different timed owner");
                    namespace release=ti2::canonical_pending_release;
                    auto aggregateRelease=cursor.registers;
                    Journal releaseWrites;
                    release::Result releaseResult;
                    require(release::process(release::Entry::service53632,aggregateRelease,read,releaseWrites,releaseResult)
                            ==release::Status::applied&&!releaseResult.releases&&!releaseWrites.size(),
                            "existing pending release helper disagrees with the untouched queue state");
                    const auto releaseBegan=nativeCount;
                    const auto releasePreludes=preludes;
                    const auto releaseInterrupts=tempoInterrupts;
                    const auto releaseRetirements=runTempoSpan(tempo::pendingReleaseReturn,tempo::End::globalControl);
                    require(cursor.registers.r[0]==aggregateRelease.r[0]&&cursor.registers.n[0]==aggregateRelease.n[0]&&
                            cursor.registers.a==aggregateRelease.a&&cursor.registers.b==aggregateRelease.b&&
                            cursor.registers.x0==aggregateRelease.x0&&cursor.registers.y0==aggregateRelease.y0&&
                            cursor.registers.y1==aggregateRelease.y1,"timed and aggregate pending release differ");
                    const auto nextGlobalBegan=nativeCount;
                    require(ref.bits(MemArea_X,0x482e3)==0,"retained MIDI dump requires an active queue owner");
                    const auto nextGlobalRetirements=runTempoSpan(tempo::globalScratchEntry,tempo::End::globalControl);
                    require(cursor.returns.size==search.returns.size+2&&cursor.returns.top[0]==0x56336&&
                            cursor.returns.top[1]==0x5384d&&
                            native.read(source::Space::y,0x4a)==phaseA&&native.read(source::Space::y,0x4b)==phaseB,
                            "next global input call lost its live frames or random phase");
                    std::cout<<"PASS retained pending release and MIDI dump pc=530b6 release_groups="<<releaseRetirements
                             <<" release_instructions="<<nextGlobalBegan.instructions-releaseBegan.instructions
                             <<" release_cycles="<<nextGlobalBegan.cycles-releaseBegan.cycles
                             <<" dump_retirements="<<nextGlobalRetirements
                             <<" dump_instructions="<<nativeCount.instructions-nextGlobalBegan.instructions
                             <<" dump_cycles="<<nativeCount.cycles-nextGlobalBegan.cycles
                             <<" preludes="<<preludes-releasePreludes<<" interrupts="<<tempoInterrupts-releaseInterrupts<<'\n';
                    namespace globalInput=ti2::canonical_global_input;
                    auto aggregateScratch=cursor.registers;
                    Journal scratchWrites;
                    require(globalInput::process(globalInput::Entry::scratch530B6,aggregateScratch,read,scratchWrites)
                            ==globalInput::Status::applied&&scratchWrites.size()==6,
                            "existing scratch producer rejected the live input");
                    const auto scratchBegan=nativeCount;
                    const auto scratchPreludes=preludes;
                    const auto scratchInterrupts=tempoInterrupts;
                    const auto scratchRetirements=runTempoSpan(tempo::globalScratchReturn,tempo::End::globalControl);
                    require(cursor.registers.a==aggregateScratch.a,"timed and aggregate scratch accumulators differ");
                    for(unsigned i=0;i<scratchWrites.size();++i){
                        const auto& record=*scratchWrites.at(i);
                        require(native.read(record.address>>24?source::Space::y:source::Space::x,
                                            record.address&0xffffffu)==record.value,
                                "timed and aggregate global scratch publications differ");
                    }
                    const auto controlBegan=nativeCount;
                    const auto controlRetirements=runTempoSpan(tempo::globalControllerLoop,tempo::End::globalControl);
                    require(cursor.returns.size==search.returns.size+2&&cursor.returns.top[0]==0x56338&&
                            cursor.returns.top[1]==0x5384d&&
                            native.read(source::Space::y,0x4a)==phaseA&&native.read(source::Space::y,0x4b)==phaseB,
                            "global controller loop lost its live frames or random phase");
                    unsigned activeRecords=0;
                    for(unsigned i=0;i<16;++i)
                        activeRecords+=ref.get(MemArea_X,0x49951+i*7)!=0;
                    std::cout<<"PASS retained scratch and controller setup pc=c1c scratch_retirements="<<scratchRetirements
                             <<" scratch_instructions="<<controlBegan.instructions-scratchBegan.instructions
                             <<" scratch_cycles="<<controlBegan.cycles-scratchBegan.cycles
                             <<" setup_retirements="<<controlRetirements
                             <<" setup_instructions="<<nativeCount.instructions-controlBegan.instructions
                             <<" setup_cycles="<<nativeCount.cycles-controlBegan.cycles
                             <<" preludes="<<preludes-scratchPreludes<<" interrupts="<<tempoInterrupts-scratchInterrupts
                             <<" active_records="<<activeRecords
                             <<" prelude_in="<<nativeDeadline-nativeCount.instructions<<'\n';
                    require(!activeRecords,"retained controller scan requires an active-record clock owner");
                    namespace control=ti2::canonical_control_service;
                    auto aggregateControls=cursor.registers;
                    Journal controlWrites;
                    control::Result controlResult;
                    require(control::process(control::Entry::ordinaryC1C,aggregateControls,read,controlWrites,controlResult)
                            ==control::Status::applied&&!controlResult.callbacks&&!controlWrites.size(),
                            "existing control service disagrees with the untouched descriptors");
                    const auto controllerBegan=nativeCount;
                    const auto controllerDeadline=nativeDeadline;
                    const auto previousLoopAddress=ref.reg(Reg_LA);
                    const auto previousLoopCount=ref.reg(Reg_LC);
                    const auto controllerRetirements=runTempoSpan(tempo::globalControlServiceReturn,tempo::End::globalControl);
                    require(cursor.registers.r[5]==aggregateControls.r[5]&&cursor.registers.a==aggregateControls.a&&
                            cursor.registers.x0==aggregateControls.x0&&cursor.returns.size==search.returns.size+1&&
                            cursor.returns.top[0]==0x5384d&&ref.reg(Reg_LA)==previousLoopAddress&&
                            ref.reg(Reg_LC)==previousLoopCount&&nativeDeadline==controllerDeadline&&
                            native.read(source::Space::y,0x4a)==phaseA&&native.read(source::Space::y,0x4b)==phaseB,
                            "retained idle controller scan lost its registers, live deadline or phase history");
                    std::cout<<"PASS retained idle controller scan pc=56338 retirements="<<controllerRetirements
                             <<" instructions="<<nativeCount.instructions-controllerBegan.instructions
                             <<" cycles="<<nativeCount.cycles-controllerBegan.cycles
                             <<" prelude_in="<<nativeDeadline-nativeCount.instructions
                             <<" reset_count="<<ref.get(MemArea_X,0x484a0)<<" reset_hold="<<ref.get(MemArea_X,0x484b3)<<'\n';
                    namespace reset=ti2::canonical_global_reset;
                    auto aggregateReset=cursor.registers;
                    Journal resetWrites;
                    reset::Result resetResult;
                    RejectResetCall unsupportedResetCall;
                    require(reset::process(reset::Entry::service52F9D,aggregateReset,read,resetWrites,
                                           unsupportedResetCall,resetResult)==reset::Status::applied&&
                            resetWrites.size()==2&&!resetResult.resetMessages&&!resetResult.outputMessages,
                            "existing reset service disagrees with the retained countdown");
                    const auto resetBegan=nativeCount;
                    const auto resetRetirements=runTempoSpan(tempo::globalResetReturn,tempo::End::globalControl);
                    require(cursor.registers.a==aggregateReset.a&&cursor.registers.x0==aggregateReset.x0,
                            "timed and aggregate reset countdown registers differ");
                    for(unsigned i=0;i<resetWrites.size();++i){
                        const auto& word=*resetWrites.at(i);
                        require(native.read(source::Space::x,word.address)==word.value,
                                "timed and aggregate reset countdown stores differ");
                    }
                    const auto seedBegan=nativeCount;
                    auto aggregateSeed=cursor.registers;
                    Journal seedWrites;
                    ti2::canonical_voice_initialization::Reject seedCalls;
                    require(bool(ti2::canonical_voice_initialization::process(tempo::seedEntry,aggregateSeed,read,
                                                                             seedWrites,seedCalls))&&seedWrites.size()==6,
                            "existing seed producer rejected the live cells");
                    const auto seedRetirements=runTempoSpan(tempo::seedLoop,tempo::End::globalControl);
                    require(cursor.returns.size==search.returns.size+2&&cursor.returns.top[0]==tempo::seedReturn&&
                            cursor.returns.top[1]==0x5384d&&native.read(source::Space::y,0x4a)==phaseA&&
                            native.read(source::Space::y,0x4b)==phaseB,
                            "retained seed preparation lost its live frames or phase history");
                    std::cout<<"PASS retained reset and seed setup pc=92a reset_retirements="<<resetRetirements
                             <<" reset_instructions="<<seedBegan.instructions-resetBegan.instructions
                             <<" reset_cycles="<<seedBegan.cycles-resetBegan.cycles
                             <<" seed_retirements="<<seedRetirements
                             <<" seed_instructions="<<nativeCount.instructions-seedBegan.instructions
                             <<" seed_cycles="<<nativeCount.cycles-seedBegan.cycles
                             <<" prelude_in="<<nativeDeadline-nativeCount.instructions<<'\n';
                    const auto seedLoopBegan=nativeCount;
                    cursor.loop={ref.reg(Reg_LA),ref.reg(Reg_LC),{}};
                    const auto seedEvidence=runCounted(cursor,tempo::seedLoopReturn,64,1,Reg_R2,2,
                        [](const auto& state){return *state.savedStatus();},
                        [](const auto& state){return *state.savedStatus();},[&](auto& state){
                            const auto status=tempo::step(state,read,writes,true,tempo::End::globalControl);
                            return status==tempo::Status::applied||status==tempo::Status::complete;
                        });
                    output.registers=cursor.registers;
                    nativeCount=cursor.counters;
                    compareRegisters(tempo::seedLoopReturn);
                    native.compare(ref);
                    ++summary.images;
                    const auto seedFinishBegan=nativeCount;
                    const auto seedFinishRetirements=runTempoSpan(tempo::seedReturn,tempo::End::globalControl);
                    require(seedEvidence.preludes&&cursor.registers.a==aggregateSeed.a&&cursor.registers.b==aggregateSeed.b&&
                            cursor.registers.r[2]==aggregateSeed.r[2]&&cursor.registers.m[2]==aggregateSeed.m[2]&&
                            native.read(source::Space::y,0x4a)==phaseA&&native.read(source::Space::y,0x4b)==phaseB,
                            "timed seed return differs from the existing seed owner");
                    for(unsigned i=0;i<seedWrites.size();++i){
                        const auto& word=*seedWrites.at(i);
                        const auto last=seedWrites.latest(word.address);
                        require(last&&native.read(word.address>>24?source::Space::y:source::Space::x,
                                                  word.address&0xffffffu)==*last,"seed history differs from the existing owner");
                    }
                    std::cout<<"PASS retained timed seed pc=5633b loop_instructions="
                             <<seedFinishBegan.instructions-seedLoopBegan.instructions
                             <<" loop_cycles="<<seedFinishBegan.cycles-seedLoopBegan.cycles
                             <<" preludes="<<seedEvidence.preludes<<" interrupts="<<seedEvidence.interrupts
                             <<" TX="<<seedEvidence.tx<<" finish_retirements="<<seedFinishRetirements
                             <<" prelude_in="<<nativeDeadline-nativeCount.instructions
                             <<" input_scratch="<<ref.get(MemArea_Y,0xb52)
                             <<" input_filter="<<ref.get(MemArea_X,0x48298)
                             <<" input_attenuate="<<ref.get(MemArea_X,0x48297)
                             <<" lfo_callback="<<std::hex<<ref.bits(MemArea_Y,0xb11)<<std::dec<<'\n';
                    namespace inputMixer=ti2::canonical_global_input_mixer;
                    auto aggregateMixer=cursor.registers;
                    Journal inputWrites;
                    inputMixer::Reject noInputHandler;
                    require(bool(inputMixer::process(inputMixer::Entry::service50565,aggregateMixer,read,
                                                     inputWrites,noInputHandler))&&!inputWrites.size(),
                            "existing input mixer rejected the untouched input cues");
                    const auto mixerBegan=nativeCount;
                    const auto mixerRetirements=runTempoSpan(tempo::inputMixerReturn,tempo::End::globalControl);
                    require(cursor.registers.a==aggregateMixer.a,"timed and aggregate input mixer accumulators differ");
                    auto aggregateConditioner=cursor.registers;
                    require(globalInput::process(globalInput::Entry::serviceD84,aggregateConditioner,read,inputWrites)
                            ==globalInput::Status::applied&&!inputWrites.size(),
                            "existing input conditioner rejected the untouched input flags");
                    const auto conditionerBegan=nativeCount;
                    const auto conditionerRetirements=runTempoSpan(tempo::inputConditionerReturn,tempo::End::globalControl);
                    require(cursor.registers.a==aggregateConditioner.a,
                            "timed and aggregate input conditioner accumulators differ");
                    const auto selectorBegan=nativeCount;
                    const auto selectorRetirements=runTempoSpan(tempo::selectedLfoEntry,tempo::End::globalControl);
                    require(cursor.returns.size==search.returns.size+2&&cursor.returns.top[0]==tempo::lfoSelectorReturn&&
                            cursor.returns.top[1]==0x5384d&&native.read(source::Space::y,0x4a)==phaseA&&
                            native.read(source::Space::y,0x4b)==phaseB,
                            "selected LFO timing entry lost its original frame or phase history");
                    std::cout<<"PASS retained input and LFO selection pc=4f1dc mixer_retirements="<<mixerRetirements
                             <<" mixer_instructions="<<conditionerBegan.instructions-mixerBegan.instructions
                             <<" mixer_cycles="<<conditionerBegan.cycles-mixerBegan.cycles
                             <<" conditioning_retirements="<<conditionerRetirements
                             <<" conditioning_instructions="<<selectorBegan.instructions-conditionerBegan.instructions
                             <<" conditioning_cycles="<<selectorBegan.cycles-conditionerBegan.cycles
                             <<" selection_retirements="<<selectorRetirements
                             <<" selection_instructions="<<nativeCount.instructions-selectorBegan.instructions
                             <<" selection_cycles="<<nativeCount.cycles-selectorBegan.cycles
                             <<" prelude_in="<<nativeDeadline-nativeCount.instructions<<'\n';
                    const auto checkCurve=[&](const char* label,unsigned continuation){
                        const auto lfoBegan=nativeCount;
                        const auto preludesBegan=preludes;
                        const auto interruptsBegan=tempoInterrupts;
                        const auto lfoPartRetirements=runTempoSpan(tempo::lfoCurveEntry,tempo::End::globalControl);
                        auto aggregateCurve=cursor.registers;
                        Journal curveWrites;
                        namespace curve=ti2::canonical_budget;
                        require(curve::process(curve::Entry::interpolate1A8,aggregateCurve,read,curveWrites)
                                ==curve::Status::applied&&curveWrites.size()==1,
                                "existing interpolation rejected the original LFO coordinates");
                        const auto curveBegan=nativeCount;
                        const auto lfoCurveRetirements=runTempoSpan(continuation,tempo::End::globalControl);
                        require(cursor.registers.a==aggregateCurve.a&&cursor.registers.r[4]==aggregateCurve.r[4]&&
                                cursor.registers.x0==aggregateCurve.x0&&cursor.registers.x1==aggregateCurve.x1&&
                                native.read(source::Space::y,0x4847a)==curveWrites.at(0)->value&&
                                cursor.returns.size==search.returns.size+2&&cursor.returns.top[0]==tempo::lfoSelectorReturn&&
                                cursor.returns.top[1]==0x5384d&&native.read(source::Space::y,0x4a)==phaseA&&
                                native.read(source::Space::y,0x4b)==phaseB,
                                "timed LFO interpolation differs from its aggregate routine or lost the original state");
                        std::cout<<"PASS retained "<<label<<" LFO curve pc="<<std::hex<<continuation<<std::dec
                                 <<" setup_retirements="<<lfoPartRetirements
                                 <<" setup_instructions="<<curveBegan.instructions-lfoBegan.instructions
                                 <<" setup_cycles="<<curveBegan.cycles-lfoBegan.cycles
                                 <<" curve_retirements="<<lfoCurveRetirements
                                 <<" curve_instructions="<<nativeCount.instructions-curveBegan.instructions
                                 <<" curve_cycles="<<nativeCount.cycles-curveBegan.cycles
                                 <<" prelude_in="<<nativeDeadline-nativeCount.instructions
                                 <<" preludes="<<preludes-preludesBegan<<" interrupts="<<tempoInterrupts-interruptsBegan
                                 <<" role="<<ref.get(MemArea_Y,0x48293)<<" lfo_clock="<<ref.get(MemArea_X,0x4806d)<<'\n';
                    };
                    namespace lfoTiming=ti2::canonical_selected_lfo_timing;
                    const auto checkRate=[&](const char* label,lfoTiming::Entry entry,unsigned continuation){
                        auto aggregateRate=cursor.registers;
                        Journal rateWrites;
                        require(lfoTiming::process(entry,aggregateRate,read,code,rateWrites)
                                ==lfoTiming::Status::applied&&rateWrites.size()>=1&&rateWrites.size()<=2,
                                "existing LFO rate owner rejected the observed role and controls");
                        const auto rateBegan=nativeCount;
                        const auto rateRetirements=runTempoSpan(continuation,tempo::End::globalControl);
                        require(cursor.registers.b==aggregateRate.b&&cursor.registers.x0==aggregateRate.x0&&
                                cursor.registers.y0==aggregateRate.y0&&cursor.returns.size==search.returns.size+2&&
                                cursor.returns.top[0]==tempo::lfoSelectorReturn&&cursor.returns.top[1]==0x5384d&&
                                native.read(source::Space::y,0x4a)==phaseA&&native.read(source::Space::y,0x4b)==phaseB,
                                "timed LFO rate differs from its aggregate routine or lost the original state");
                        for(unsigned i=0;i<rateWrites.size();++i){
                            const auto& word=*rateWrites.at(i);
                            const auto bank=word.address>>24;
                            const auto address=word.address&0xffffffu;
                            const auto value=bank==2?code(address):read(source::Space(bank),address);
                            require(value&&*value==word.value,"timed and aggregate LFO rate stores differ");
                        }
                        std::cout<<"PASS retained "<<label<<" LFO rate pc="<<std::hex<<continuation<<std::dec
                                 <<" retirements="<<rateRetirements
                                 <<" instructions="<<nativeCount.instructions-rateBegan.instructions
                                 <<" cycles="<<nativeCount.cycles-rateBegan.cycles<<" stores="<<rateWrites.size()
                                 <<" prelude_in="<<nativeDeadline-nativeCount.instructions<<'\n';
                    };
                    checkCurve("first",tempo::firstLfoCurveReturn);
                    checkRate("first",lfoTiming::Entry::first4F13B,tempo::firstLfoRateReturn);
                    checkCurve("second",tempo::secondLfoCurveReturn);
                    checkRate("second",lfoTiming::Entry::second4F154,tempo::secondLfoRateReturn);
                    checkCurve("third",tempo::thirdLfoCurveReturn);
                    constexpr unsigned timerControl=0xffff8f;
                    const auto timerAtEntry=ti2::source_bindings::stored(boardReference.read(timerControl,Nop));
                    const auto transportRead=[&](source::Space area,unsigned address)->std::optional<int>{
                        if(area==source::Space::x&&address==timerControl)return timerAtEntry;
                        return read(area,address);
                    };
                    auto aggregateTransport=cursor.registers;
                    Journal transportWrites;
                    require(lfoTiming::process(lfoTiming::Entry::third4F165,aggregateTransport,transportRead,code,transportWrites)
                            ==lfoTiming::Status::applied&&transportWrites.size()==4,
                            "aggregate LFO transport did not reach the original timer path");
                    const auto transportBegan=nativeCount;
                    const auto transportRetirements=runTempoSpan(tempo::lfoTimerEnable,tempo::End::globalControl);
                    require(cursor.registers.a==aggregateTransport.a&&cursor.registers.b==aggregateTransport.b&&
                            cursor.registers.y0==aggregateTransport.y0&&cursor.registers.y1==aggregateTransport.y1&&
                            cursor.registers.x1==aggregateTransport.x1&&cursor.returns.size==search.returns.size+2&&
                            cursor.returns.top[0]==tempo::lfoSelectorReturn&&cursor.returns.top[1]==0x5384d&&
                            native.read(source::Space::y,0x4a)==phaseA&&native.read(source::Space::y,0x4b)==phaseB,
                            "timed LFO transport differs from its aggregate routine or lost the original state");
                    for(unsigned i=0;i<2;++i){
                        const auto& word=*transportWrites.at(i);
                        const auto value=read(source::Space(word.address>>24),word.address&0xffffffu);
                        require(value&&*value==word.value,"timed and aggregate LFO transport stores differ");
                    }
                    std::cout<<"PASS retained LFO transport pc=4f175 retirements="<<transportRetirements
                             <<" instructions="<<nativeCount.instructions-transportBegan.instructions
                             <<" cycles="<<nativeCount.cycles-transportBegan.cycles
                             <<" prelude_in="<<nativeDeadline-nativeCount.instructions
                             <<" timer="<<std::hex<<boardReference.read(timerControl,Nop)<<std::dec<<'\n';
                    // The retained ESAI fixture disables timer ticks in both
                    // arms. Their register writes are still live.
                    fullBoard::timers::Snapshot timers;
                    timers.observed=timers.nextService=timers.lastUpdate=nativeCount.instructions;
                    timers.interval=2048;
                    for(unsigned i=0;i<timers.timers.size();++i){
                        const auto control=timerControl-4*i;
                        timers.timers[i]={boardReference.read(control,Nop),boardReference.read(control-1,Nop),
                                         boardReference.read(control-2,Nop),boardReference.read(control-3,Nop)};
                    }
                    require(!(timers.timers[0].control&1u)&&
                            disabledTimerRegisters.emplace().prepareActual(timers)==fullBoard::timers::Status::applied,
                            "original LFO timer register state needs another timer policy");
                    const auto timerBegan=nativeCount;
                    const auto timerRetirements=runTempoSpan(tempo::lfoSelectorReturn,tempo::End::globalControl);
                    for(unsigned i=2;i<transportWrites.size();++i){
                        const auto& word=*transportWrites.at(i);
                        const auto bank=word.address>>24;
                        const auto address=word.address&0xffffffu;
                        const auto value=bank==2?code(address):read(source::Space(bank),address);
                        require(value&&*value==word.value,"timed and aggregate LFO timer/vector publications differ");
                    }
                    require(cursor.returns.size==search.returns.size+1&&cursor.returns.top[0]==0x5384d&&
                            cursor.registers.x0==aggregateTransport.x0&&native.read(source::Space::y,0x4a)==phaseA&&
                            native.read(source::Space::y,0x4b)==phaseB,"LFO timer return lost its caller context");
                    std::cout<<"PASS retained LFO timer and vector pc=5633f retirements="<<timerRetirements
                             <<" instructions="<<nativeCount.instructions-timerBegan.instructions
                             <<" cycles="<<nativeCount.cycles-timerBegan.cycles
                             <<" prelude_in="<<nativeDeadline-nativeCount.instructions
                             <<" serial_first="<<ref.get(MemArea_X,0x482be)
                             <<" serial_second="<<ref.get(MemArea_X,0x482bf)
                             <<" serial_count="<<ref.get(MemArea_Y,0x52059)<<'\n';
                    const auto serialCallerBegan=nativeCount;
                    const auto serialCallerRetirements=runTempoSpan(tempo::serialEntry,tempo::End::globalControl);
                    require(cursor.returns.size==search.returns.size+2&&cursor.returns.top[0]==tempo::serialReturn&&
                            cursor.returns.top[1]==0x5384d&&!mode.prevented,"serial gate has an unqualified caller");
                    namespace serial=ti2::canonical_serial_sync;
                    serial::Session<Journal,1> serialBody;
                    auto aggregateSerial=cursor.registers;
                    Journal serialWrites;
                    const auto serialBegan=nativeCount;
                    const auto quiet=nativeDeadline-serialBegan.instructions;
                    require(quiet&&serialBody.begin(tempo::serialEntry,aggregateSerial,serialWrites,
                                   {mode.arithmetic,mode.mask,serial::Processing::ordinary,mode.prevented})
                                ==serial::Status::ready&&serialBody.certifyThrough(quiet-1)&&
                            serialBody.resume(aggregateSerial,serialWrites,read,quiet)==serial::Status::applied,
                            "native serial session requires the active serial handoff");
                    const auto serialRetirements=runTempoSpan(tempo::serialReturn,tempo::End::globalControl);
                    require(cursor.registers.a==aggregateSerial.a&&cursor.registers.b==aggregateSerial.b&&
                            cursor.registers.x0==aggregateSerial.x0&&!serialWrites.size(),
                            "timed serial return differs from the native serial session");
                    const auto serialFinishBegan=nativeCount;
                    const auto serialFinishRetirements=runTempoSpan(tempo::globalControlReturn,tempo::End::globalControl);
                    require(cursor.returns.size==search.returns.size&&cursor.returns.top[0]==search.returns.top[0]&&
                            native.read(source::Space::y,0x4a)==phaseA&&native.read(source::Space::y,0x4b)==phaseB,
                            "serial gate changed the original frame or phase history");
                    std::cout<<"PASS retained serial gate pc=5384d caller_retirements="<<serialCallerRetirements
                             <<" caller_instructions="<<serialBegan.instructions-serialCallerBegan.instructions
                             <<" serial_retirements="<<serialRetirements
                             <<" serial_instructions="<<serialFinishBegan.instructions-serialBegan.instructions
                             <<" serial_cycles="<<serialFinishBegan.cycles-serialBegan.cycles
                             <<" finish_retirements="<<serialFinishRetirements
                             <<" next_prelude_in="<<nativeDeadline-nativeCount.instructions
                             <<" frame_count="<<ref.get(MemArea_X,0x1fae)
                             <<" frame_activity="<<ref.get(MemArea_X,0x1fab)
                             <<" program_service="<<ref.get(MemArea_X,0x559fa)<<'\n';
                    auto aggregateCounter=cursor.registers;
                    Journal counterWrites;
                    namespace frame=ti2::canonical_frame_utilities;
                    frame::Reject noFrameCall;
                    require(bool(frame::process(tempo::frameCounterEntry,aggregateCounter,read,counterWrites,noFrameCall))&&
                            counterWrites.size()==1,"native frame counter rejected the live idle flags");
                    const auto counterBegan=nativeCount;
                    const auto counterRetirements=runTempoSpan(tempo::frameCounterReturn,tempo::End::postSerial);
                    require(cursor.registers.a==aggregateCounter.a&&cursor.registers.b==aggregateCounter.b&&
                            native.read(source::Space::x,0x1fae)==counterWrites.at(0)->value,
                            "timed frame counter differs from the aggregate counter");
                    const auto retiredBegan=nativeCount;
                    const auto retiredRetirements=runTempoSpan(tempo::frameRetiredReturn,tempo::End::postSerial);
                    auto aggregateProgram=cursor.registers;
                    Journal programWrites;
                    namespace frameService=ti2::canonical_frame_service;
                    ti2::canonical_clock::detail::IO<decltype(read),Journal> programIO{read,programWrites};
                    require(frameService::detail::execute(tempo::frameProgramService,aggregateProgram,programIO,
                                                          frameService::RejectCalls{})&&
                            programIO.status==frameService::Status::applied,
                            "native program service needs a different callback owner");
                    const auto programBegan=nativeCount;
                    const auto programPreludes=preludes;
                    const auto programInterrupts=tempoInterrupts;
                    const auto programRetirements=runTempoSpan(tempo::frameProgramReturn,tempo::End::postSerial);
                    require(cursor.registers.a==aggregateProgram.a&&cursor.registers.r[1]==aggregateProgram.r[1]&&
                            cursor.registers.r[4]==aggregateProgram.r[4]&&
                            native.read(source::Space::y,0x4a)==phaseA&&native.read(source::Space::y,0x4b)==phaseB&&
                            cursor.returns.size==search.returns.size&&cursor.returns.top[0]==search.returns.top[0],
                            "timed program service differs or lost the original frame or phase history");
                    for(unsigned i=0;i<programWrites.size();++i)
                        require(programWrites.at(i)->address==0x54132,"timed program service unexpectedly used an authored target");
                    if(const auto latest=programWrites.latest(0x54132))
                        require(native.read(source::Space::x,0x54132)==*latest,"timed program service cursor store differs");
                    std::cout<<"PASS retained post-serial program service pc=53853 counter_retirements="<<counterRetirements
                             <<" counter_instructions="<<retiredBegan.instructions-counterBegan.instructions
                             <<" counter_cycles="<<retiredBegan.cycles-counterBegan.cycles
                             <<" retired_graph_retirements="<<retiredRetirements
                             <<" program_retirements="<<programRetirements
                             <<" program_instructions="<<nativeCount.instructions-programBegan.instructions
                             <<" program_cycles="<<nativeCount.cycles-programBegan.cycles
                             <<" program_preludes="<<preludes-programPreludes<<" program_interrupts="<<tempoInterrupts-programInterrupts
                             <<" next_prelude_in="<<nativeDeadline-nativeCount.instructions
                             <<" load="<<ref.get(MemArea_X,0x55248)<<" work="<<ref.get(MemArea_X,0x548d8)<<'\n';
                    auto aggregateGovernor=cursor.registers;
                    Journal governorWrites;
                    namespace governor=ti2::canonical_load_governor;
                    governor::Frontier frontier;
                    require(governor::process(governor::Entry::prefix548EA,aggregateGovernor,read,governorWrites,frontier)
                            ==governor::Status::applied&&governorWrites.size()==1&&frontier.delayNops&&
                            frontier.nextEntry==tempo::governorMeterCall,"native governor prefix rejected the live idle flags");
                    const auto governorBegan=nativeCount;
                    const auto governorSetupRetirements=runTempoSpan(tempo::governorDelay,tempo::End::postSerial);
                    require(unsigned(ti2::wave_cache::transfer(cursor.registers.a))==frontier.delayNops,
                            "governor idle loop count disagrees with the native prefix");
                    const auto governorDelayBegan=nativeCount;
                    cursor.loop={ref.reg(Reg_LA),ref.reg(Reg_LC),{}};
                    const auto governorEvidence=runCounted(cursor,tempo::governorDelayReturn,frontier.delayNops+64,1,Reg_R7,7,
                        [](const auto& state){return *state.savedStatus();},
                        [](const auto& state){return *state.savedStatus();},[&](auto& state){
                            const auto status=tempo::step(state,read,writes,true,tempo::End::postSerial,1,code);
                            return status==tempo::Status::applied||status==tempo::Status::complete;
                        });
                    output.registers=cursor.registers;
                    nativeCount=cursor.counters;
                    compareRegisters(tempo::governorDelayReturn);
                    native.compare(ref);
                    ++summary.images;
                    const auto governorFinishBegan=nativeCount;
                    const auto governorFinishRetirements=runTempoSpan(tempo::governorMeterCall,tempo::End::postSerial);
                    require(cursor.registers.a==aggregateGovernor.a&&cursor.registers.x0==aggregateGovernor.x0&&
                            native.read(source::Space::x,0x548ce)==governorWrites.at(0)->value&&
                            native.read(source::Space::y,0x4a)==phaseA&&native.read(source::Space::y,0x4b)==phaseB&&
                            cursor.returns.size==search.returns.size+1&&cursor.returns.top[0]==tempo::governorReturn,
                            "governor prefix disagrees with its native aggregate or lost the live phase history");
                    std::cout<<"PASS retained governor prefix pc=54902 setup_retirements="<<governorSetupRetirements
                             <<" setup_instructions="<<governorDelayBegan.instructions-governorBegan.instructions
                             <<" setup_cycles="<<governorDelayBegan.cycles-governorBegan.cycles
                             <<" idle_nops="<<frontier.delayNops
                             <<" loop_instructions="<<governorFinishBegan.instructions-governorDelayBegan.instructions
                             <<" loop_cycles="<<governorFinishBegan.cycles-governorDelayBegan.cycles
                             <<" loop_preludes="<<governorEvidence.preludes<<" loop_interrupts="<<governorEvidence.interrupts
                             <<" loop_TX="<<governorEvidence.tx<<" finish_retirements="<<governorFinishRetirements
                             <<" next_prelude_in="<<nativeDeadline-nativeCount.instructions<<'\n';
                    auto aggregateMeter=cursor.registers;
                    auto aggregateGovernorTail=cursor.registers;
                    Journal meterWrites;
                    Journal governorTailWrites;
                    namespace budget=ti2::canonical_budget;
                    require(budget::process(budget::Entry::ringMeter55267,aggregateMeter,read,meterWrites)
                            ==budget::Status::applied&&meterWrites.size()==1,
                            "native ring meter rejected the live ring inputs");
                    governor::Frontier tailFrontier;
                    require(governor::process(governor::Entry::resume54902,aggregateGovernorTail,read,governorTailWrites,tailFrontier)
                            ==governor::Status::applied&&tailFrontier.loads==1&&!tailFrontier.steals&&
                            !tailFrontier.qualityRequests,"native governor continuation rejected the live load state");
                    const auto meterBegan=nativeCount;
                    const auto meterRetirements=runTempoSpan(tempo::governorMeterReturn,tempo::End::postSerial);
                    require(cursor.registers.a==aggregateMeter.a&&cursor.registers.b==aggregateMeter.b&&
                            cursor.registers.x0==aggregateMeter.x0&&cursor.registers.x1==aggregateMeter.x1&&
                            cursor.registers.y0==aggregateMeter.y0&&cursor.registers.y1==aggregateMeter.y1&&
                            native.read(source::Space::x,0x55249)==meterWrites.at(0)->value&&
                            native.read(source::Space::y,0x4a)==phaseA&&native.read(source::Space::y,0x4b)==phaseB,
                            "timed ring meter differs from its native aggregate or changed the live phase history");
                    std::cout<<"PASS retained governor ring meter pc=54904 retirements="<<meterRetirements
                             <<" instructions="<<nativeCount.instructions-meterBegan.instructions
                             <<" cycles="<<nativeCount.cycles-meterBegan.cycles
                             <<" next_prelude_in="<<nativeDeadline-nativeCount.instructions
                             <<" load_d0="<<ref.get(MemArea_X,0x548d0)<<" load_d4="<<ref.get(MemArea_X,0x548d4)
                             <<" quality_current="<<ref.get(MemArea_X,0x54a2d)
                             <<" quality_override="<<ref.get(MemArea_X,0x54a2f)<<'\n';
                    const auto loadBegan=nativeCount;
                    const auto loadRetirements=runTempoSpan(tempo::governorQualityEntry,tempo::End::postSerial);
                    auto aggregateQuality=cursor.registers;
                    Journal qualityWrites;
                    require(bool(ti2::canonical_quality::process(tempo::governorQualityEntry,aggregateQuality,read,qualityWrites))&&
                            qualityWrites.size()>1,"native quality tables rejected the live selector request");
                    const auto qualityBegan=nativeCount;
                    const auto qualityRetirements=runTempoSpan(tempo::governorQualitySelectors,tempo::End::postSerial);
                    require(cursor.returns.size==search.returns.size+2&&cursor.returns.top[0]==tempo::governorQualityReturn&&
                            cursor.returns.top[1]==tempo::governorReturn&&native.read(source::Space::y,0x4a)==phaseA&&
                            native.read(source::Space::y,0x4b)==phaseB,
                            "governor quality request lost the live governor frame or source phase state");
                    std::cout<<"PASS retained low-load quality request pc=54a3e load_retirements="<<loadRetirements
                             <<" load_instructions="<<qualityBegan.instructions-loadBegan.instructions
                             <<" load_cycles="<<qualityBegan.cycles-loadBegan.cycles
                             <<" quality_retirements="<<qualityRetirements
                             <<" quality_instructions="<<nativeCount.instructions-qualityBegan.instructions
                             <<" quality_cycles="<<nativeCount.cycles-qualityBegan.cycles
                             <<" next_prelude_in="<<nativeDeadline-nativeCount.instructions
                             <<" requested="<<ref.get(MemArea_X,0x54a2c)
                             <<" previous="<<ref.get(MemArea_X,0x54a2d)<<'\n';
                    const auto qualityTablesBegan=nativeCount;
                    const auto qualityTableRetirements=runTempoSpan(tempo::governorQualityReturn,tempo::End::postSerial);
                    require(cursor.registers.a==aggregateQuality.a&&cursor.registers.b==aggregateQuality.b&&
                            cursor.registers.r[0]==aggregateQuality.r[0]&&cursor.registers.r[5]==aggregateQuality.r[5]&&
                            cursor.registers.x0==aggregateQuality.x0&&cursor.registers.x1==aggregateQuality.x1&&
                            cursor.registers.y0==aggregateQuality.y0&&cursor.registers.y1==aggregateQuality.y1&&
                            cursor.returns.size==search.returns.size+1&&cursor.returns.top[0]==tempo::governorReturn&&
                            native.read(source::Space::y,0x4a)==phaseA&&native.read(source::Space::y,0x4b)==phaseB,
                            "timed quality tables differ from the aggregate owner or lost the live context");
                    for(unsigned i=0;i<qualityWrites.size();++i){
                        const auto& word=*qualityWrites.at(i);
                        const auto value=read(source::Space(word.address>>24),word.address&0xffffffu);
                        require(value==qualityWrites.latest(word.address),"timed quality table store differs");
                    }
                    std::cout<<"PASS retained quality tables pc=5494e retirements="<<qualityTableRetirements
                             <<" instructions="<<nativeCount.instructions-qualityTablesBegan.instructions
                             <<" cycles="<<nativeCount.cycles-qualityTablesBegan.cycles
                             <<" stores="<<qualityWrites.size()
                             <<" next_prelude_in="<<nativeDeadline-nativeCount.instructions
                             <<" quality="<<ref.get(MemArea_X,0x54a2d)
                             <<" target="<<ref.get(MemArea_X,0x5413b)
                             <<" pending="<<ref.get(MemArea_X,0x54144)<<'\n';
                    const auto governorTailBegan=nativeCount;
                    const auto governorTailRetirements=runTempoSpan(tempo::governorReturn,tempo::End::postSerial);
                    require(cursor.registers.r==aggregateGovernorTail.r&&cursor.registers.n==aggregateGovernorTail.n&&
                            cursor.registers.m==aggregateGovernorTail.m&&cursor.registers.x0==aggregateGovernorTail.x0&&
                            cursor.registers.x1==aggregateGovernorTail.x1&&cursor.registers.y0==aggregateGovernorTail.y0&&
                            cursor.registers.y1==aggregateGovernorTail.y1&&cursor.registers.a==aggregateGovernorTail.a&&
                            cursor.registers.b==aggregateGovernorTail.b,"timed governor tail disagrees with aggregate registers");
                    for(unsigned i=0;i<governorTailWrites.size();++i){
                        const auto& word=*governorTailWrites.at(i);
                        const auto value=read(source::Space(word.address>>24),word.address&0xffffffu);
                        require(value==governorTailWrites.latest(word.address),"timed governor tail store differs");
                    }
                    auto aggregateQualityFinish=cursor.registers;
                    Journal qualityFinishWrites;
                    require(bool(ti2::canonical_quality::process(0x54ae2,aggregateQualityFinish,read,qualityFinishWrites))&&
                            !qualityFinishWrites.size(),"native frame finish rejected the live quality state");
                    const auto governorTailFinished=nativeCount;
                    const auto voiceEntryRetirements=runTempoSpan(tempo::frameVoiceEntry,tempo::End::postSerial);
                    require(cursor.registers.a==aggregateQualityFinish.a&&cursor.returns.size==search.returns.size&&
                            cursor.returns.top[0]==search.returns.top[0]&&
                            native.read(source::Space::y,0x4a)==phaseA&&native.read(source::Space::y,0x4b)==phaseB,
                            "voice reentry lost the retained phase, quality state or old return frame");
                    std::cout<<"PASS retained voice reentry pc=de0 tail_retirements="<<governorTailRetirements
                             <<" tail_instructions="<<governorTailFinished.instructions-governorTailBegan.instructions
                             <<" tail_cycles="<<governorTailFinished.cycles-governorTailBegan.cycles
                             <<" entry_retirements="<<voiceEntryRetirements
                             <<" entry_instructions="<<nativeCount.instructions-governorTailFinished.instructions
                             <<" entry_cycles="<<nativeCount.cycles-governorTailFinished.cycles
                             <<" next_prelude_in="<<nativeDeadline-nativeCount.instructions
                             <<" physical_voice_count="<<ref.get(MemArea_X,0x49236)
                             <<" cached_descriptor="<<std::hex<<ref.bits(MemArea_X,0x548d6)<<std::dec<<'\n';
                    const auto dispatchBegan=nativeCount;
                    const auto dispatchRetirements=runTempoSpan(tempo::scheduleOtherProgram,tempo::End::schedule);
                    require(native.read(source::Space::y,0x4a)==phaseA&&native.read(source::Space::y,0x4b)==phaseB,
                            "next program scan changed the shared oscillator phase history");
                    std::cout<<"PASS retained voice scheduler dispatch pc="<<std::hex<<cursor.pc<<std::dec
                             <<" retirements="<<dispatchRetirements
                             <<" instructions="<<nativeCount.instructions-dispatchBegan.instructions
                             <<" cycles="<<nativeCount.cycles-dispatchBegan.cycles
                             <<" next_prelude_in="<<nativeDeadline-nativeCount.instructions
                             <<" program_type="<<ref.get(MemArea_X,ref.reg(Reg_R1)+3)
                             <<" selected="<<std::hex<<ref.bits(MemArea_X,0x54132)
                             <<" previous="<<ref.bits(MemArea_X,0x545fb)<<std::dec<<'\n';
                    require(cursor.pc==tempo::scheduleOtherProgram,"fixture selected a different program type on reentry");
                    const auto scheduleCacheBegan=nativeCount;
                    const auto cachedRetirements=runTempoSpan(tempo::scheduleCacheEntry,tempo::End::schedule);
                    require(cursor.pc==tempo::scheduleCacheEntry&&cursor.returns.size==search.returns.size&&
                            cursor.returns.top[0]==search.returns.top[0]&&native.read(source::Space::y,0x4a)==phaseA&&
                            native.read(source::Space::y,0x4b)==phaseB,"next cached visit lost the live phase or caller state");
                    std::cout<<"PASS retained next cache caller pc=53859 retirements="<<cachedRetirements
                             <<" instructions="<<nativeCount.instructions-scheduleCacheBegan.instructions
                             <<" cycles="<<nativeCount.cycles-scheduleCacheBegan.cycles
                             <<" next_prelude_in="<<nativeDeadline-nativeCount.instructions
                             <<" cache_pending_flag="<<ref.get(MemArea_Y,0x5fba9)
                             <<" cache_generator="<<ref.get(MemArea_Y,0x5fba8)<<'\n';
                    namespace cache=ti2::canonical_cache_workspace;
                    const auto idleBegan=nativeCount;
                    const auto idlePreludes=preludes,idleInterrupts=tempoInterrupts;
                    const auto idleCaller=runTempoSpan(tempo::cacheService,tempo::End::cacheIdle);
                    auto preparedAge=cursor.registers;
                    unsigned cacheTarget=0;
                    Journal cacheAgeWrites;
                    require(cache::age(cache::AgeEntry::begin5FBD2,preparedAge,read,cacheAgeWrites,cacheTarget)
                            ==cache::Status::applied&&cacheTarget==0x101&&cacheAgeWrites.size()==1,
                            "native cache age did not select the original short path");
                    const auto idleAge=runTempoSpan(tempo::cacheAgeReturn,tempo::End::cacheIdle);
                    const auto ageKey=ti2::wave_cache::key(source::Space::y,0x5fbd1);
                    require(cursor.registers.a==preparedAge.a&&cursor.registers.x0==preparedAge.x0&&
                            cacheAgeWrites.latest(ageKey)==read(source::Space::y,0x5fbd1),
                            "timed cache age differs from its existing native owner");
                    const auto idleMeter=runTempoSpan(tempo::cacheReturn,tempo::End::cacheIdle);
                    require(cursor.returns.size==search.returns.size&&cursor.returns.top[0]==search.returns.top[0]&&
                            native.read(source::Space::y,0x4a)==phaseA&&native.read(source::Space::y,0x4b)==phaseB,
                            "next cache return lost the retained phase or caller state");
                    std::cout<<"PASS retained idle cache service pc=5385b caller_retirements="<<idleCaller
                             <<" age_retirements="<<idleAge<<" meter_retirements="<<idleMeter
                             <<" instructions="<<nativeCount.instructions-idleBegan.instructions
                             <<" cycles="<<nativeCount.cycles-idleBegan.cycles
                             <<" preludes="<<preludes-idlePreludes<<" interrupts="<<tempoInterrupts-idleInterrupts
                             <<" next_prelude_in="<<nativeDeadline-nativeCount.instructions<<'\n';
                    namespace buffers=ti2::canonical_buffer_owner;
                    auto aggregateBuffer=cursor.registers;
                    Journal bufferWrites;
                    require(buffers::process(buffers::Entry::service5CC42,aggregateBuffer,read,bufferWrites)
                            ==buffers::Status::applied&&!bufferWrites.latest(0x5cc40)&&!bufferWrites.latest(0x5cc41),
                            "retained selector did not take the expected no-swap path");
                    const auto bufferBegan=nativeCount;
                    const auto bufferPreludes=preludes,bufferInterrupts=tempoInterrupts;
                    const auto bufferRetirements=runTempoSpan(tempo::retainedProgramEntry,tempo::End::postCache);
                    output.registers=aggregateBuffer;
                    compareRegisters(tempo::retainedProgramEntry);
                    for(unsigned i=0;i<bufferWrites.size();++i){
                        const auto& word=*bufferWrites.at(i);
                        const auto value=read(source::Space(word.address>>24),word.address&0xffffffu);
                        require(value==bufferWrites.latest(word.address),"timed buffer selector store differs");
                    }
                    require(cursor.returns.size==search.returns.size&&cursor.returns.top[0]==search.returns.top[0]&&
                            native.read(source::Space::y,0x4a)==phaseA&&native.read(source::Space::y,0x4b)==phaseB,
                            "post-cache buffer selector lost the retained phase or caller state");
                    std::cout<<"PASS retained buffer selector pc=545fe retirements="<<bufferRetirements
                             <<" instructions="<<nativeCount.instructions-bufferBegan.instructions
                             <<" cycles="<<nativeCount.cycles-bufferBegan.cycles
                             <<" preludes="<<preludes-bufferPreludes<<" interrupts="<<tempoInterrupts-bufferInterrupts
                             <<" stores="<<bufferWrites.size()<<" next_prelude_in="<<nativeDeadline-nativeCount.instructions<<'\n';
                    const auto programGateBegan=nativeCount;
                    const auto gatePreludes=preludes,gateInterrupts=tempoInterrupts;
                    const auto previousProgram=read(source::Space::x,0x545fb);
                    const auto gateRetirements=runTempoSpan(tempo::scheduleWorkEntry,tempo::End::retainedProgram);
                    require(cursor.pc==tempo::scheduleWorkEntry&&cursor.returns.size==search.returns.size+1&&
                            cursor.returns.top[0]==tempo::retainedContextReturn&&cursor.returns.top[1]==search.returns.top[0]&&
                            previousProgram&&cursor.registers.r[1]==(unsigned(*previousProgram)&0xffffffu)&&
                            read(source::Space::x,0x545fb)==previousProgram&&read(source::Space::x,0x545fc)==0&&
                            native.read(source::Space::y,0x4a)==phaseA&&native.read(source::Space::y,0x4b)==phaseB,
                            "retained program gate changed the selected program or caller state");
                    std::cout<<"PASS retained program context call pc=5430b retirements="<<gateRetirements
                             <<" instructions="<<nativeCount.instructions-programGateBegan.instructions
                             <<" cycles="<<nativeCount.cycles-programGateBegan.cycles
                             <<" preludes="<<preludes-gatePreludes<<" interrupts="<<tempoInterrupts-gateInterrupts
                             <<" next_prelude_in="<<nativeDeadline-nativeCount.instructions<<'\n';
                }

            }
        }
        break;
    }
    originalX.setWriteTxCallback({});
    originalY.setWriteTxCallback({});
    boardReference.setExecCallback({});
    originalClock.setEnabled(false);
    require(masterVectors&&summary.signalWords&&primaryFrames&&secondaryFrames,
            "primary TX did not carry the original Y-frame producer's oscillator words");
    std::cout<<"PASS retained primary waiting waits="<<summary.waits<<" bridges="<<summary.bridges
             <<" retirements="<<summary.retirements
             <<" X_frames="<<primaryFrames<<" Y_frames="<<secondaryFrames<<" master_vectors="<<masterVectors
             <<" nonzero_TX2="<<summary.signalWords<<" instructions="<<nativeCount.instructions-initial.instructions
             <<" model_cycles="<<nativeCount.cycles-initial.cycles<<'\n';
    return summary;
}

enum class MainBus {none, postmix, insertAndPostmix, full, raw511, liveFx, primaryTransmit,
                    primaryWaits, primaryRetire, primaryCycle, primaryCycleInput, primaryCycleInputMarker};

void compareVoiceSchedule(Reference& ref, const construction::Plan& plan,
                          unsigned master, unsigned words, char** files, unsigned entry,
                          const NativeMemory* authenticated=nullptr,bool admitExtra=false,
                          const ti2::source_bindings::Resources* sourceTemplates=nullptr,
                          bool originalMain=false,unsigned firstModel=0,bool activeCache=false,
                          bool physicalRing=false,bool alternateSource=false,bool splitSource=false,
                          MainBus mainBus=MainBus::none) {
    namespace schedule=ti2::canonical_voice_schedule;
    namespace supervisor=ti2::canonical_supervisor_schedule;
    constexpr unsigned work1=0x78000, work2=0x78100;
    constexpr unsigned physical1=0x50,physical2=0x82,expanded2=voiceExpanded+59;
    prepareVoiceVisit(ref,firstModel);
    const auto x=[&](unsigned at,int value){ref.put(MemArea_X,at,value);};
    const auto y=[&](unsigned at,int value){ref.put(MemArea_Y,at,value);};
    if(alternateSource){
        // Start in the genuine ordinary P430 epoch. P72F changes it on
        // the first voice so subsequent work sees retained Alternate code.
        x(0x4816d,1);x(0x48167,0x400000);
    }
    if(splitSource){
        x(voicePart+0x20,0x50201);
        x(0x48167,0x400000);
    }
    for(unsigned i=0;i<50;++i){
        x(physical2+i,ref.get(MemArea_X,physical1+i));
        y(physical2+i,ref.get(MemArea_Y,physical1+i));
    }
    for(unsigned i=0;i<59;++i)x(expanded2+i,0);
    x(physical2+0x2b,expanded2);
    x(physical2+0x2e,67*65536);
    x(physical2+0x26,0x470000);
    x(physical2+0x27,0x3a000);
    // Two selected-program work entries before the first P54419 load. The
    // original and native schedulers own allocation, graph execution and save.
    for(unsigned row:{work1,work2}){
        for(unsigned i=0;i<0x15;++i)x(row+i,0);
        x(row,int(plan.program));
        x(row+3,row==work1?work2:work1);
        x(row+4,row==work1?work2:work1);
        x(row+7,0x30000);
        x(row+8,0x50000);
        x(row+0xf,0x7fffff);
        x(row+0x10,-1);
        x(row+0x14,row==work1?physical1:physical2);
    }
    x(0x1f44,work1);
    x(0x1f3e,2);
    x(0x1f47,0);
    x(0x1f6f,0);
    x(0x1f70,0);
    x(0x1f52,0);
    x(0x5413a,0x100000);
    x(0x5413b,0x600);
    x(0x5413c,0x100000);
    x(0x548d6,0x400000);
    x(0x5413d,0);
    x(0x54143,0);
    x(0x1f3f,0);
    x(0x1f40,0);
    x(0x54ab3,0);
    x(0x543ce,0);
    y(0x28,512);
    y(0x29,9);
    y(0x2b,9);
    y(0x48,9);
    constexpr unsigned controlOutput=0x6c002,audioOutput=0x6c003;
    constexpr unsigned waveId=1, cacheRow=0x5ff2c+2*waveId, pendingDefinition=0x5fb90;
    constexpr unsigned ringBegin=0x4a000,ringEnd=0x4c000;
    const bool verifyRing=physicalRing||mainBus!=MainBus::none;
    const bool authoredRingMarker=mainBus==MainBus::primaryCycleInputMarker;
    const bool nextInput=mainBus==MainBus::primaryCycleInput||authoredRingMarker;
    if(nextInput){
        // The indicator continuation consults the selected UI part and its
        // selected-program cell. Bind them to this already installed program
        // before either side begins the retained note and clock history.
        y(0x48468,voicePart);
        x(voicePart+0x126,int(plan.program));
    }
    const bool cycle=mainBus==MainBus::primaryCycle||nextInput;
    const bool primary=mainBus==MainBus::primaryTransmit||mainBus==MainBus::primaryWaits||mainBus==MainBus::primaryRetire||cycle;
    const bool fullMain=mainBus==MainBus::full||mainBus==MainBus::raw511||mainBus==MainBus::liveFx||primary;
    const bool drainsInsert=mainBus==MainBus::insertAndPostmix||fullMain;
    const unsigned ringOffset=physicalRing?4:12;
    const bool retained=entry==0x545fe;
    if(authenticated){
        x(0x54131,int(plan.program));x(0x54133,int(plan.program));
        x(0x1f39,0);x(0x1f3b,0x20000);x(0x1f49,0x10000);
        x(0x545fb,retained?int(plan.program):-1);x(0x53c5d,0);x(0x1f4f,0);
        if(retained){
            x(0x54144,admitExtra?0:1);
            if(admitExtra){
                x(0x1f45,0);x(0x5412e,0);x(0x1f5b,0x10000);x(0x548d4,0x100000);
                // P56006 resolves PART through the saved program record,
                // independently of the active physical-note X0 pointer.
                x(0x1f76,voicePart);
                x(0xb89,0);y(0xb89,-1);
            }
        }
        x(controlOutput,0);x(audioOutput,0);
        // Original idle-cache branch with a coherent untouched resource
        // queue. The earlier graph allocator already owns its free table.
        for(unsigned at:{0x53b07u,0x53b09u,0x53b0au,0x53b0bu,0x53b0cu,0x53b0du,
                        0x55249u,0x5524au,0x5cc3eu})x(at,0);
        y(0x4d,0);y(0x5fbd1,8);y(0x5fba8,0);y(0x5fba9,0);
        x(0x55248,0x400000);
        // A stopped builder and a real direct-output descriptor over the
        // oscillator work mix. No synthetic audio enters this output row.
        x(0x550a3,0);x(0x550a6,0);y(0x48293,1);
        y(0x55251,0x1800);y(0x55252,1);
        y(0x1800,0x55435);x(0x1801,0xc00);
        y(0x1803,1);y(0x1804,0);y(0x6f819,0x6e000);
        if(originalMain){x(plan.program+0x3e,voicePart);x(0x1f76,voicePart);}
        if(verifyRing){
            x(0x55247,ringBegin);
            y(0x29,6);y(0x1800,0x55440);x(0x1801,int(ringOffset));
            y(voicePart+0x169+0x111,0x400000);
            // The original P51422 test route isolates the source from the
            // filter state while still taking its real VCA and pan path.
            x(voicePart+0x93,1);x(voicePart+0x23,0);
            for(unsigned i=0;i<3;++i){
                x(0xb43+i,i==2?-0x400000:0x400000);
                y(0xb43+i,i==1?-0x400000:0x400000);
            }
            // Held notes have the original working VCA and pan histories.
            // The source buffers themselves remain empty until the graph runs.
            for(unsigned base:{voiceExpanded,expanded2}){
                x(base+0x24,0x400000);x(base+0x25,0x200000);x(base+0x26,0x200000);
            }
            for(unsigned at=ringBegin;at<ringEnd;++at)y(at,0);
        }
        if(physicalRing)x(0x53c5d,int(plan.program));
        if(mainBus!=MainBus::none){
            // Configure the real MAIN postmix descriptors to the two slots
            // the primary audio bus reads on successive half frames.
            x(voicePart+0x2e,0x401800);y(voicePart+0x169+0x29,0x400000);
            x(0x46d2b,0);
            x(0x1f00,drainsInsert?0x1e80:0x90000);
            x(0x1f01,drainsInsert?0x1ec0:0x92000);
            if(mainBus==MainBus::liveFx){
                // Use the drain's original on-chip Y spans for voice
                // output. The matching on-chip X spans retain the samples
                // consumed by postmix after the Y ring is cleared.
                x(0x1f50,ref.get(MemArea_X,0x1f00));x(0x1f51,ref.get(MemArea_X,0x1f01));
                // Use the live gain constants from the original Tape
                // comparison. Construction uses a separate loader fixture.
                x(0x1f04,0x7fffff);x(0x1f05,0x400000);
                x(0x1fa7,128);x(0x1fa8,0xc0000);
            }
            x(0x1800,0x55440);x(0x1802,0x6c004);x(0x1803,1);
            x(0x1805,0x55440);x(0x1806,28);x(0x1807,0x6c004);x(0x1808,1);
            y(0x1805,0x55440);y(0x1808,1);y(0x1809,0);y(0x55252,2);
            x(0x6c004,0x100000);
        }
        if(fullMain){
            // Active voice bus with neutral global FX. All intermediate
            // nodes, including the separate late delay gate, come from 56525.
            x(0x1f4c,1);
            x(0x1f6d,0);
            x(0x1f6e,0x7fffff);
            x(0x566b1,mainBus==MainBus::raw511?0x1000:0);
        }
        if(activeCache){
            require(ref.dmaPort&&ref.bits(MemArea_X,cacheRow-1),"selected cache source is absent from ROM");
            y(voicePart+0x169+0x11,waveId);
            for(unsigned i=0;i<100;++i)x(0x5ff2c+2*i,0);
            y(0x4c,-1);
        }
    }
    auto engine=makeEngine(files);
    auto journal=std::make_unique<schedule::Journal>();
    auto native=std::make_unique<NativeMemory>(ref);
    unsigned cachePayloadBegin=0,cachePayloadEnd=0,cacheSampleReads=0;
    bool countCacheReads=false;
    const auto read=[&](source::Space bank,unsigned at)->std::optional<int>{
        if(at>=0xc0000)return {};
        const auto value=native->read(bank,at);
        if(countCacheReads&&bank==source::Space::x&&at>=cachePayloadBegin&&at<cachePayloadEnd&&value)
            ++cacheSampleReads;
        return value;
    };
    const auto code=[&](unsigned at)->std::optional<int>{
        if(at>=0xc0000)return {};
        return at<0x20000?native->p[at]:native->x[at];
    };
    const auto authentic=[&](unsigned at)->std::optional<int>{
        if(!authenticated||at>=0xc0000)return {};
        return at<0x20000?authenticated->p[at]:authenticated->x[at];
    };
    const auto findPlan=[&](unsigned program,int identity)->const construction::Plan*{
        return program==plan.program&&identity==plan.identity?&plan:nullptr;
    };
    const auto advance=[](unsigned at,int displacement,unsigned modifier){
        return dsp_lab::runtime::advanceDsp56300Address24(
            at,displacement,modifier,dsp_lab::runtime::AddressDirection::add);
    };
    std::vector<int> masterBefore;
    for(unsigned i=0;i<words;++i)masterBefore.push_back(ref.get(MemArea_X,master+i));
    std::array<unsigned,2> live{};
    std::array<int,2> phase{};
    const auto& graph=plan.graphs[1];
    const auto& phaseNode=graph.nodes[graph.sources[1].firstNode+2];
    require(phaseNode.constructor==0x58f42,"scheduled Wavetable phase node missing");
    unsigned stages=0,stores=0,completed=0,compiled=0,cacheReturns=0,outputVisits=0;
    unsigned cacheFrames=0,dmaReturns=0,qualityStores=0;
    unsigned nonzeroRingWords=0,insertWords=0,liveDelayOwners=0;
    unsigned tapeOwner=0,tapeVisits=0,nonzeroTapeReadHistories=0;
    std::array<unsigned,2> tapeCursors{};
    PrimaryTransmit primaryOutput;
    std::array<unsigned,2> delayIdentities{},delayWriteCursors{};
    int decodedDefinition=0;
    const auto cacheScratch=std::make_unique<ti2::canonical_cache_service::Scratch>();
    const auto cacheResult=std::make_unique<ti2::canonical_cache_service::Result>();
    const auto builderScratch=std::make_unique<ti2::canonical_program_builder::Scratch>();
    const auto built=std::make_unique<ti2::canonical_program_builder::Output>();
    const unsigned frames=mainBus==MainBus::liveFx?8:2;
    for(unsigned frame=0;frame<frames;++frame){
        if(splitSource){
            // Change the quality receiver while preserving the selected
            // Split graph and retained physical records.
            x(0x4816d,int(frame));
            native->x[0x4816d]=int(frame);
        }
        ref.resetRegisters();
        ref.traceN4=verifyRing;
        ref.lastN4Writer=0;
        ref.traceN3=splitSource;
        ref.lastN3Writer=0;
        ref.reg(Reg_R7,0x4a800);
        ref.reg(Reg_LA,0x13579);
        if(originalMain){
            // The fixture skips the next global epoch. Re-enter through
            // the real selected-program PART call before taking DE0 again.
            namespace part=ti2::canonical_part_context;
            ref.reg(Reg_R1,plan.program);
            auto context=readCallerRegisters(ref);
            journal->clear();
            require(part::process(part::Entry::part257,context,read,*journal)==part::Status::applied,
                    "native actual PART select failed");
            native->publish(*journal);
            ref.call(0x257);
            ref.runTo(returnPc);
            const auto actual=readCallerRegisters(ref);
            require(actual.r==context.r&&actual.n==context.n&&actual.m==context.m&&actual.b==context.b,
                    "actual P257 registers differ");
            require(ref.get(MemArea_X,0)==voicePart&&native->read(source::Space::x,0)==voicePart,
                    "actual P257 did not bind the live PART");
            ref.resetRegisters();
            ref.reg(Reg_R7,0x4a800);
            ref.reg(Reg_LA,0x13579);
        }
        ref.call(entry);
        native->p[callPc]=ref.get(MemArea_P,callPc);
        native->p[callPc+1]=ref.get(MemArea_P,callPc+1);
        auto registers=readCallerRegisters(ref);
        supervisor::Cursor program;
        if(retained)program.entry=0x545fe;
        schedule::Cursor voice;
        voice.entry=entry;
        ti2::canonical_registers::ReturnStack stack;
        stack.size=1;
        stack.top[0]=returnPc;
        countCacheReads=activeCache&&frame!=0;
        bool done=false;
        for(unsigned attempt=0;attempt<128&&!done;++attempt){
            journal->clear();
            const auto epoch=ti2::quality_owner::OscillatorCode::ordinary;
            if(authenticated){
                const auto result=engine->stepTI2CanonicalSupervisorSchedule(
                    program,registers,read,code,authentic,*journal,findPlan,advance,stack,0x13579,0);
                if(!result)std::cerr<<"supervisor frame="<<frame<<" step="<<attempt<<" stage="<<unsigned(program.stage)
                   <<" voice_stage="<<unsigned(program.voice.stage)<<" status="<<unsigned(result.status)
                   <<" endpoint="<<std::hex<<result.endpoint<<" work="<<program.voice.workCall.nextEntry
                   <<" extra="<<program.extra.nextEntry<<" R3="<<registers.r[3]<<" R5="<<registers.r[5]<<std::dec<<'\n';
                if(!result&&(alternateSource||splitSource)&&program.voice.stage==schedule::Stage::work){
                    namespace Voice=ti2::canonical_voice_graph;
                    namespace Quality=ti2::canonical_quality;
                    auto checkedEpoch=epoch;
                    const auto selection=Quality::readOscillatorCode(code,authentic,*journal,checkedEpoch);
                    auto q=registers;
                    auto pending=std::make_unique<schedule::Journal>();
                    Voice::Result graphResult;
                    const auto primary=[&](const auto& regs,const auto& memory,auto& writes){
                        virion::Engine::TI2CanonicalPrimaryVector vector;
                        const auto source=engine->renderTI2CanonicalPrimarySource(
                            regs,checkedEpoch,memory,code,writes,vector,advance);
                        if(source!=ti2::canonical_primary_frontend::Status::applied){
                            virion::Engine::TI2CanonicalPrimaryPreparation preparation;
                            const auto prep=engine->prepareTI2CanonicalPrimarySource(
                                regs,checkedEpoch,memory,writes,preparation,advance);
                            std::cerr<<"Alternate primary status="<<unsigned(source)<<" preparation="<<unsigned(prep)
                                     <<" M6="<<std::hex<<regs.m[6]<<" N6="<<regs.n[6]<<std::dec<<'\n';
                        }
                        return source==ti2::canonical_primary_frontend::Status::applied;
                    };
                    const auto graph=Voice::begin(q,read,*pending,graphResult,advance,primary);
                    std::cerr<<"Alternate diagnosis selection="<<unsigned(selection)<<" epoch="<<unsigned(checkedEpoch)
                             <<" graph="<<unsigned(graph)<<" Y46A5D="<<native->read(source::Space::y,0x46a5d)<<'\n';
                }
                require(bool(result),"native supervisor scheduler rejected");
                compiled+=result.compiledSources;
                completed+=result.workReturned;
                done=result.nextEntry==(retained?0x5385f:0x53859);
            }else{
                schedule::Result result;
                const auto status=engine->stepTI2CanonicalVoiceSchedule(
                    voice,plan,epoch,registers,read,code,*journal,result,advance);
                if(status!=schedule::Status::applied)
                    std::cerr<<"schedule frame="<<frame<<" step="<<attempt<<" phase="
                             <<unsigned(voice.stage)<<" work="<<std::hex<<voice.workCall.nextEntry
                             <<" R3="<<registers.r[3]<<" R5="<<registers.r[5]
                             <<" status="<<std::dec<<unsigned(status)<<'\n';
                require(status==schedule::Status::applied,"native E8E/5443D scheduler rejected");
                compiled+=result.compiledSources;
                completed+=result.workReturned;
                done=result.complete;
            }
            if(alternateSource||splitSource){
                for(unsigned at:ti2::canonical_quality::oscillatorCodeCells)
                    qualityStores+=journal->latest((2u<<24)|at).has_value();
            }
            native->publish(*journal);
            stores+=unsigned(journal->size());
            ++stages;
        }
        countCacheReads=false;
        require(done&&(authenticated?program.voice.visits:voice.visits)==2,
                "native scheduler did not render two work entries");
        if(authenticated){
            if(verifyRing){
                unsigned beforeMix=0x53e14;
                if(mainBus!=MainBus::none){
                    beforeMix=0;
                    const auto& audio=plan.graphs[2];
                    const unsigned descriptor=drainsInsert?0x5cc08:0x563c0;
                    for(unsigned i=0;i<audio.nodeCount;++i){
                        const auto& node=audio.nodes[i];
                        if(node.descriptor==descriptor&&node.hasRuntime){beforeMix=unsigned(node.runtime);break;}
                    }
                    require(beforeMix,"MAIN did not construct the selected audio node");
                }
                ref.runTo(beforeMix);
                unsigned voiceWords=0;
                const auto offset=ref.get(MemArea_X,0x54139);
                for(unsigned sourceAddress:{0x1f50u,0x1f51u}){
                    const auto mixed=advance(ref.bits(MemArea_X,sourceAddress),offset,ref.reg(Reg_M6));
                    require(mixed&&*mixed<0xc0000-64,"direct ring source spans left RAM");
                    for(unsigned i=0;i<64;++i)voiceWords+=ref.get(MemArea_Y,*mixed+i)!=0;
                }
                if(!voiceWords)std::cerr<<"ring source offset="<<offset<<" gate="<<ref.get(MemArea_X,0x1f86)
                    <<" left="<<ref.get(MemArea_X,0x46d01)<<" right="<<ref.get(MemArea_X,0x46d03)<<'\n';
                require(voiceWords>0,"held source graph did not write the selected audio buffer spans");
                if(drainsInsert)insertWords+=voiceWords;
            }
            if(mainBus==MainBus::liveFx){
                const auto& audio=plan.graphs[2];
                const auto writer=std::find_if(audio.nodes.begin(),audio.nodes.begin()+audio.nodeCount,
                    [](const auto& node){return node.constructor==0x5c301;});
                require(writer!=audio.nodes.begin()+audio.nodeCount,"MAIN Tape writer was not compiled");
                ref.runToDispatch(unsigned(writer->runtime),writer->arguments);
                const auto source=ref.bits(MemArea_X,writer->arguments+1);
                const auto stride=ref.bits(MemArea_Y,0x27);
                require((source+stride)<0xc0000-64,"MAIN Tape writer source left RAM");
                unsigned signal=0;
                for(unsigned i=0;i<64;++i)signal+=ref.get(MemArea_X,source+stride+i)!=0;
                require(signal>0,"held voices did not reach the original Tape writer input");
            }
            ref.runTo(retained?0x5385f:0x53859);
            if(mainBus==MainBus::liveFx){
                const auto& audio=plan.graphs[2];
                unsigned tapeAllocators=0;
                for(unsigned i=0;i<audio.nodeCount;++i){
                    const auto& node=audio.nodes[i];
                    if(node.constructor!=0x5c3d0 ||
                       ref.bits(MemArea_X,node.arguments+1)!=0x573a7)continue;
                    const auto port=ref.bits(MemArea_X,node.arguments+2);
                    require(port>0&&port<0xc0000,"missing bound MAIN Tape port");
                    const auto identity=ref.bits(MemArea_X,port);
                    if(identity<0x6f8bd||identity>=0xc0000-7)
                        std::cerr<<"MAIN Tape frame="<<frame<<" inline="<<std::hex
                                 <<ref.bits(MemArea_X,node.arguments)<<" port="<<port<<" descriptor="<<identity
                                 <<" capacity="<<ref.bits(MemArea_X,0x573a7)<<" mix="<<ref.bits(MemArea_X,0x5668f)
                                 <<" heap="<<ref.bits(MemArea_X,0x53b06)<<std::dec<<'\n';
                    require(identity>=0x6f8bd&&identity<0xc0000-7,"missing active MAIN Tape descriptor");
                    std::array<unsigned,2> cursors{};
                    for(unsigned channel=0;channel<cursors.size();++channel){
                        const auto offset=channel*4;
                        const auto base=ref.bits(MemArea_X,identity+offset+2);
                        const auto count=ref.bits(MemArea_X,identity+offset+3);
                        cursors[channel]=ref.bits(MemArea_X,identity+offset);
                        require(base>=0x6f8bd&&base<0xc0000&&count&&count<=0xc0000-base&&
                                cursors[channel]>=base&&cursors[channel]-base<count,
                                "MAIN Tape bank cursor left its physical allocation");
                        if(frame)require(cursors[channel]!=tapeCursors[channel],"MAIN Tape stopped writing a retained bank");
                    }
                    if(frame)require(identity==tapeOwner,"MAIN Tape changed owners across sustained visits");
                    tapeCursors=cursors;
                    tapeOwner=identity;
                    unsigned liveReads=0,written=0;
                    const auto base=ref.bits(MemArea_X,identity+2);
                    const auto count=ref.bits(MemArea_X,identity+3);
                    for(unsigned i=1;i<=64;++i)
                        written+=ref.bits(MemArea_X,base+(cursors[0]-base+count-i)%count)!=0;
                    require(written>0,"MAIN Tape did not write the voice signal into the retained ring");
                    for(unsigned readIndex=0;readIndex<audio.nodeCount;++readIndex){
                        const auto& reader=audio.nodes[readIndex];
                        if(reader.constructor==0x5c1c1&&ref.bits(MemArea_X,reader.arguments)==port)
                            liveReads+=ref.get(MemArea_X,reader.arguments+4)!=0;
                    }
                    require(frame>=3||!liveReads,"MAIN Tape returned before its initial minimum delay");
                    nonzeroTapeReadHistories+=liveReads;
                    ++tapeAllocators;
                }
                require(tapeAllocators==1,"expected one active stereo MAIN Tape owner");
                ++tapeVisits;
            }
            if(mainBus==MainBus::raw511){
                const auto& audio=plan.graphs[2];
                unsigned channel=0;
                for(unsigned i=0;i<audio.nodeCount;++i){
                    const auto& node=audio.nodes[i];
                    if(node.constructor!=0x5c3d0)continue;
                    require(channel<delayIdentities.size(),"unexpected MAIN late delay owner");
                    const auto identity=ref.bits(MemArea_X,node.arguments);
                    require(identity>=0x6f8bd&&identity<0xc0000-7,"invalid live MAIN late delay descriptor");
                    const auto cursor=ref.bits(MemArea_X,identity);
                    const auto base=ref.bits(MemArea_X,identity+2);
                    const auto count=ref.bits(MemArea_X,identity+3);
                    require(base>=0x6f8bd&&base<0xc0000&&count&&count<=0xc0000-base&&
                            cursor>=base&&cursor-base<count,"MAIN late delay writer did not retain a valid cursor");
                    if(frame)require(identity==delayIdentities[channel]&&cursor!=delayWriteCursors[channel],
                                    "MAIN late delay did not reuse and advance its retained owner");
                    delayIdentities[channel]=identity;
                    delayWriteCursors[channel]=cursor;
                    ++channel;
                }
                require(channel==delayIdentities.size()&&delayIdentities[0]!=delayIdentities[1],
                        "expected independent MAIN late delay channel owners");
                liveDelayOwners+=channel;
            }
            TReg5 sc;
            require(ref.dsp.readReg(Reg_SC,sc)&&sc.var==1&&ref.reg(Reg_SP)==1&&
                    ref.reg(Reg_SSH)==returnPc&&ref.reg(Reg_LA)==0x13579,
                    "supervisor did not preserve the outer context at its actual continuation");
            require(ref.get(MemArea_X,controlOutput)!=0,"compiled control gain graph must produce output");
            if(!originalMain&&!physicalRing)require(ref.get(MemArea_X,audioOutput)!=0,
                                     "compiled audio gain graph must produce output");
            if(verifyRing){
                unsigned nonzero=0;
                for(unsigned at=ringBegin;at<ringEnd;++at)nonzero+=ref.get(MemArea_Y,at)!=0;
                // The active Tape cohort starts from cold delay memory.
                // Require stereo output after the delay has had time to fill.
                const bool requireSignal=mainBus!=MainBus::liveFx||frame+1==frames;
                if(requireSignal)require(nonzero>0,"direct output did not place any oscillator words into the Y ring");
                if(mainBus!=MainBus::none&&requireSignal){
                    for(unsigned lane:{12u,28u}){
                        unsigned signal=0;
                        for(unsigned at=ringBegin+lane;at<ringEnd;at+=32)signal+=ref.get(MemArea_Y,at)!=0;
                        require(signal>0,"MAIN postmix left one of the stereo lanes silent");
                    }
                }
                nonzeroRingWords+=nonzero;
            }
        }else checkOriginalReturn(ref);
        native->compare(ref);
        if(alternateSource||splitSource){
            auto epoch=ti2::quality_owner::OscillatorCode::ordinary;
            const auto expected=alternateSource||frame?ti2::quality_owner::OscillatorCode::alternate:
                ti2::quality_owner::OscillatorCode::ordinary;
            require(ti2::canonical_quality::readOscillatorCode(code,authentic,*journal,epoch)==
                        ti2::canonical_quality::Status::applied&&
                        epoch==expected,
                    "Primary source code did not survive across real work visits");
        }
        auto actual=readCallerRegisters(ref);
        require(actual.r[3]==registers.r[3]&&actual.r[5]==registers.r[5],
                "scheduler work continuation registers differ");
        if(authenticated&&!retained){
            namespace cache=ti2::canonical_cache_service;
            namespace events=ti2::wave_cache::service;
            ti2::resource_completion::State manager;
            manager.configured=true;
            manager.heap={native->x.data()+0x80000,0x80000,0x40000};
            require(ti2::canonical_resources::gatherManager(read,manager)==cache::Status::applied,
                    "invalid retained allocator at cache entry");
            auto cursor=cache::begin(registers,0);
            require(bool(cursor),"invalid real cache continuation");
            if(activeCache){
                const int selected=frame?decodedDefinition:int(pendingDefinition);
                require(ref.get(MemArea_X,cacheRow)==selected,"oscillator did not select the declared cache row");
            }
            unsigned cacheStages=0,ageRows=0;
            const bool ageDue=mainBus==MainBus::liveFx&&ref.get(MemArea_Y,0x5fbd1)==1;
            // P5FBDE visits the inclusive original table, then tests its
            // first out-of-range address. Budget and DMA guards still apply.
            constexpr unsigned ageVisits=(0x5fff3-0x5ff2c)/2+2;
            const unsigned cacheLimit=activeCache?256u:ageDue?ageVisits+2:8u;
            std::optional<events::Transfer> transfer;
            while(cursor->phase!=cache::Phase::done){
                require(++cacheStages<=cacheLimit,"cache continuation exceeded its stage bound");
                ageRows+=cursor->phase==cache::Phase::ageRow;
                require(cache::step(read,manager,*cursor,registers.r[7],*cacheScratch,*cacheResult)
                            ==cache::Status::applied,
                        "native cache service rejected");
                require(activeCache||(!cacheResult->commands.size()&&!cacheResult->plan.manager.dma.token()),
                        "unexpected DMA in the declared idle cache fixture");
                if(const auto issued=events::issued(manager,cacheResult->plan.manager))transfer=issued;
                if(cacheResult->frame)++cacheFrames;
                native->publish(cacheResult->plan.writes);
                manager=cacheResult->plan.manager;
                cursor=cacheResult->cursor;
            }
            require(mainBus!=MainBus::liveFx||ageRows==(ageDue?ageVisits:0u),"MAIN Tape cache age sweep did not match its table");
            require(cursor->completion==cache::Completion::idle,"cache did not finish within its declared budget");
            ref.runTo(0x5385b,nullptr,activeCache);
            require(ref.reg(Reg_SP)==1&&ref.reg(Reg_SSH)==returnPc,
                    "original cache return lost the frame caller");
            const auto compareRegisters=[&](const auto& predicted){
                actual=readCallerRegisters(ref);
                const auto equal=[](const char* name,unsigned index,auto expected,auto observed){
                    if(expected==observed)return true;
                    std::cerr<<name<<index<<" native="<<std::hex<<expected<<" original="
                             <<observed<<std::dec<<'\n';
                    return false;
                };
                bool exact=true;
                for(unsigned i=0;i<8;++i){
                    exact&=equal("R",i,predicted.r[i],actual.r[i]);
                    exact&=equal("N",i,predicted.n[i],actual.n[i]);
                    exact&=equal("M",i,predicted.m[i],actual.m[i]);
                }
                exact&=equal("X",0,predicted.x0,actual.x0);
                exact&=equal("X",1,predicted.x1,actual.x1);
                exact&=equal("Y",0,predicted.y0,actual.y0);
                exact&=equal("Y",1,predicted.y1,actual.y1);
                exact&=equal("A",0,predicted.a,actual.a);
                exact&=equal("B",0,predicted.b,actual.b);
                if(!exact){
                    std::cerr<<"after scheduler PC="<<std::hex<<ref.dsp.getPC().var;
                    const auto describeWriter=[&](const char* name,unsigned writer){
                        const compiler::EmittedNode* nearest=nullptr;
                        for(const auto& programGraph:plan.graphs){
                            for(unsigned i=0;i<programGraph.nodeCount;++i){
                                const auto& node=programGraph.nodes[i];
                                if(!node.hasRuntime||node.runtime<=0||unsigned(node.runtime)>writer)
                                    continue;
                                if(!nearest||node.runtime>nearest->runtime)nearest=&node;
                            }
                        }
                        std::cerr<<" last changed "<<name<<" at P"<<writer;
                        if(nearest)std::cerr<<" relocated="<<nearest->runtime<<" descriptor="<<nearest->descriptor
                                            <<" constructor="<<nearest->constructor
                                            <<" offset="<<writer-unsigned(nearest->runtime);
                    };
                    if(ref.traceN3){
                        describeWriter("N3",ref.lastN3Writer);
                        std::cerr<<" predecessor="<<ref.lastN3Predecessor;
                    }
                    if(ref.traceN4)describeWriter("N4",ref.lastN4Writer);
                    std::cerr<<std::dec<<'\n';
                }
                require(exact,"active scheduler/cache complete register mismatch");
            };
            if(activeCache){
                auto& dma=ref.dmaPort->getDMA();
                compareRegisters(cursor->registers);
                constexpr int irqWait=0x1e80;
                for(unsigned i=0;i<32;++i){
                    ref.dsp.memWriteP(irqWait+i,0);
                    native->p[irqWait+i]=0;
                }
                // Give the original DMA its actual completion event while
                // stopped at the same published cache-return boundary.
                while(manager.dma.token()){
                    require(transfer&&dmaReturns<8,"cache DMA did not produce a bounded transfer");
                    ref.dsp.fastForward(0x10000,0x10000);
                    dma.exec();
                    require(ref.dsp.hasPendingInterrupt(0x18)&&!(dma.getDCR(0)&0x800000),
                            "cache DMA lacked its genuine vector18 completion");
                    const auto& q=cursor->registers;
                    events::DmaEvent event{transfer->token,0x18,dma.getDSR(0),dma.getDDR(0),
                        int(dma.getDCO(0)),dma.getDCR(0),{q.r[6],q.m[6],q.a}};
                    require(events::completeDma(read,manager,*transfer,event,cacheResult->plan)==events::Status::applied,
                            "native cache rejected the actual DMA completion");
                    native->publish(cacheResult->plan.writes);
                    transfer=events::issued(manager,cacheResult->plan.manager);
                    manager=cacheResult->plan.manager;
                    const auto sr=ref.reg(Reg_SR);
                    ref.dsp.setPC(irqWait);
                    ref.reg(Reg_SR,sr&~0x300u);
                    for(unsigned step=0;;++step){
                        const auto pc=ref.dsp.getPC().var;
                        if(pc==0x0db5||pc==0x0db7)break;
                        if(pc<irqWait||pc>=irqWait+32||step>=32){
                            std::cerr<<"DMA entry PC="<<std::hex<<pc<<" SR="<<ref.reg(Reg_SR)
                                     <<" VBA="<<ref.reg(Reg_VBA)<<std::dec<<'\n';
                            throw std::runtime_error("DMA did not enter its actual vector18 body");
                        }
                        ref.dsp.execInterpreter();
                    }
                    ref.runTo(0x0ddd,nullptr,true);
                    ref.dsp.execInterpreter();
                    require(ref.dsp.getPC().var>=irqWait&&ref.dsp.getPC().var<irqWait+32,
                            "DMA did not return to its declared wait site");
                    ref.dsp.setPC(0x5385b);
                    ref.reg(Reg_SR,sr);
                    ++dmaReturns;
                }
                const int definition=ref.get(MemArea_X,cacheRow);
                require(definition>=0x6f8bd&&definition!=pendingDefinition&&cacheFrames,
                        "the selected wave did not publish decoded data");
                if(frame)require(definition==decodedDefinition,"retained cache identity changed");
                decodedDefinition=definition;
                const auto size=ref.get(MemArea_X,unsigned(definition)+1);
                require(size>45&&unsigned(definition)+unsigned(size)<0xc0000,"invalid decoded sample span");
                cachePayloadBegin=unsigned(definition)+45;
                cachePayloadEnd=unsigned(definition)+unsigned(size);
            }
            compareRegisters(cursor->registers);
            native->compare(ref);
            journal->clear();
            const auto postCache=ti2::canonical_post_cache_frame::prepareRetained(
                *cursor,registers,read,*journal);
            require(postCache&&postCache.continuation==0x545fe,"native post-cache buffer service rejected");
            native->publish(*journal);
            ref.runTo(postCache.continuation);
            compareRegisters(registers);
            supervisor::Cursor retainedVisit;
            retainedVisit.entry=0x545fe;
            unsigned nextEntry=0;
            for(unsigned i=0;i<4&&!nextEntry;++i){
                journal->clear();
                const auto result=engine->stepTI2CanonicalSupervisorSchedule(
                    retainedVisit,registers,read,code,authentic,*journal,findPlan,advance,stack,0x13579,0);
                require(result&&!result.workReturned,"idle retained-graph continuation rejected");
                native->publish(*journal);
                nextEntry=result.nextEntry;
            }
            require(nextEntry==0x5385f,"idle retained visit did not reach main output tail");
            ref.runTo(nextEntry);
            compareRegisters(registers);
            native->compare(ref);
            ++cacheReturns;

            namespace preOutput=ti2::canonical_pre_output_frame;
            namespace builder=ti2::canonical_program_builder;
            builder::Cursor input;
            journal->clear();
            const auto pre=preOutput::begin(registers,read,*journal,input);
            require(pre&&pre.continuation==0x53861&&sourceTemplates,
                    "input service did not reach the original builder call");
            native->publish(*journal);
            ref.runTo(pre.continuation);
            compareRegisters(input.registers);

            const auto writable=[](unsigned at){return at<0xc0000;};
            const auto build=builder::step(input,manager,*sourceTemplates,&plan,{},
                read,writable,writable,*builderScratch,*built);
            require(build&&built->cursor.phase==builder::Phase::done&&!built->commands.size()&&!built->graph,
                    "idle fixture did not return from the original builder call");
            native->publish(built->plan.writes);
            ref.runTo(0x53863);
            compareRegisters(built->cursor.registers);

            ref.dsp.execInterpreter();
            require(ref.dsp.getPC().var==0x53c24,"original resource call entry");
            preOutput::resource::Execution resource;
            require(resource.prepareActualDisabled(ref.dsp.getInstructionCounter(),0,
                        activeCache?ti2::resource_completion::pointer(manager.dma.control):0,
                        int(manager.dma.source),int(manager.dma.destination),manager.dma.counter,false,false),
                    "invalid disabled DMA fixture");
            registers=built->cursor.registers;
            journal->clear();
            const auto reclaimed=preOutput::finishDMAOnly(built->cursor,registers,resource,read,*journal,
                                                         activeCache?4096:64);
            if(!reclaimed||reclaimed.continuation!=0x53865){
                std::cerr<<"reclamation endpoint="<<std::hex<<reclaimed.endpoint<<std::dec
                         <<" status="<<reclaimed.dependencyStatus<<'\n';
                throw std::runtime_error("resource reclamation did not return");
            }
            native->publish(*journal);
            ref.runTo(reclaimed.continuation);
            compareRegisters(registers);

            namespace wait=ti2::canonical_wait_epoch;
            wait::Cursor output;
            journal->clear();
            const auto prepared=wait::prepareFromMainTail(registers,read,*journal,output);
            require(prepared&&prepared.nextEntry==0x55257,"native output wait preparation rejected");
            native->publish(*journal);
            ref.runTo(prepared.nextEntry);
            compareRegisters(output.registers);
            const auto offset=native->read(source::Space::y,0x27);
            const auto stride=native->read(source::Space::y,0x16);
            require(offset>=0&&offset<64&&stride==1,"invalid output descriptor geometry");
            const unsigned first=verifyRing?ringBegin+ringOffset+32*unsigned(offset):0xc00+unsigned(offset);
            const unsigned step=verifyRing?32:1;
            require(!verifyRing||first+63*step<ringEnd,"output descriptor left the physical ring");
            std::array<int,64> before{};
            for(unsigned i=0;i<before.size();++i)before[i]=native->read(source::Space::y,first+i*step);

            wait::Cursor next;
            journal->clear();
            require(bool(engine->stepTI2CanonicalWaitEpoch(output,read,*journal,next))&&
                        next.phase==wait::Phase::budget55259,"native oscillator output descriptor rejected");
            native->publish(*journal);
            ref.runTo(0x55259);
            compareRegisters(next.registers);
            native->compare(ref);
            bool changed=false;
            for(unsigned i=0;i<before.size();++i)
                changed|=before[i]!=native->read(source::Space::y,first+i*step);
            if(mainBus!=MainBus::liveFx||frame+1==frames)
                require(changed,"oscillator output scaling is silent or vacuous");
            ++outputVisits;
            if(primary&&frame==1){
                // Start the repeated-wait consumer at the last shaped frame.
                // Its first complete wait can cross the ring-meter margin.
                const bool repeated=mainBus==MainBus::primaryWaits||cycle;
                primaryOutput=comparePrimaryTransmit(ref,*native,next,
                    first-ringOffset+(repeated?63u*step:0),cycle?256u:repeated?4u:1u,
                    mainBus==MainBus::primaryRetire||cycle,nextInput,authoredRingMarker);
                require(!cycle||primaryOutput.waits>4,"primary cycle did not exercise a sustained wait span");
            }
        }
        unsigned rowIndex=0;
        for(unsigned row:{work1,work2}){
            const auto current=ref.bits(MemArea_X,row+0x11);
            require(current&&current!=master,"missing scheduled live allocation");
            if(frame)require(current==live[rowIndex],"scheduled work discarded retained graph");
            live[rowIndex]=current;
            const auto observed=ref.get(MemArea_X,current+phaseNode.arguments+7-master);
            require(observed!=phase[rowIndex],"scheduled phase did not advance");
            phase[rowIndex++]=observed;
        }
        require(live[0]!=live[1],"two work entries share a live graph");
        for(unsigned i=0;i<words;++i)
            require(ref.get(MemArea_X,master+i)==masterBefore[i],"scheduler changed master graph");
    }
    require(completed==frames*(admitExtra?3u:2u)&&compiled==frames*(admitExtra?6u:4u),
            "scheduled source work was vacuous");
    require(!activeCache||(cacheFrames&&dmaReturns&&cacheSampleReads),
            "active cache handoff did not supply nonzero decoded samples to the next voice visit");
    require(!(alternateSource||splitSource)||qualityStores>=3,"mixed P72F code-store witness was vacuous");
    require(mainBus!=MainBus::raw511||liveDelayOwners==4,"MAIN late delay did not keep both channel owners across visits");
    require(mainBus!=MainBus::liveFx||(tapeVisits==frames&&nonzeroTapeReadHistories),
            "MAIN Tape did not return a nonzero delayed signal");
    std::cout<<"PASS complete retained voice schedule entry="<<std::hex<<entry<<std::dec
             <<" frames="<<frames<<" work_returns="<<completed<<" compiled_sources="<<compiled
             <<" stages="<<stages<<" stores="<<stores<<" idle_cache_returns="<<cacheReturns
             <<" active_output_visits="<<outputVisits
             <<" decoded_cache_frames="<<cacheFrames<<" cache_dma_returns="<<dmaReturns
             <<" cached_sample_reads="<<cacheSampleReads
             <<" nonzero_ring_words="<<nonzeroRingWords
             <<" nonzero_insert_words="<<insertWords
             <<" nonzero_primary_words="<<primaryOutput.signalWords
             <<" live_late_delay_owners="<<liveDelayOwners
             <<" live_tape_visits="<<tapeVisits<<" nonzero_tape_read_histories="<<nonzeroTapeReadHistories
             <<" alternate_source_code_stores="<<qualityStores
             <<" exact_image_words="
             <<(2+2*cacheReturns+outputVisits+primaryOutput.images)*(native->p.size()+native->x.size()+native->y.size())<<'\n';
}
#endif
} // namespace

int main(int argc, char** argv) {
    try {
#ifdef VIRION_COMPILED_WORK_ENGINE
        const bool transition = argc == 10 && std::string_view(argv[9]) == "transition";
        const bool dualWavetable = argc == 10 && std::string_view(argv[9]) == "dual-wavetable";
        const bool ordinarySchedule = argc == 10 && std::string_view(argv[9]) == "schedule-ordinary";
        const bool alternateSchedule = argc == 10 && std::string_view(argv[9]) == "schedule-alternate";
        const bool mainTail = argc == 10 && std::string_view(argv[9]) == "schedule-main-tail-program";
        const bool mainInsert = argc == 10 && std::string_view(argv[9]) == "schedule-main-insert-program";
        const bool primaryWaits = argc == 10 && std::string_view(argv[9]) == "schedule-cache-primary-waits-program";
        const bool primaryRetire = argc == 10 && std::string_view(argv[9]) == "schedule-cache-primary-retire-program";
        const bool primaryCycle = argc == 10 && std::string_view(argv[9]) == "schedule-cache-primary-cycle-program";
        const bool authoredRingMarker = argc == 10 && std::string_view(argv[9]) ==
                                        "schedule-cache-primary-cycle-input-marker-program";
        const bool primaryCycleInput = argc == 10 && std::string_view(argv[9]) == "schedule-cache-primary-cycle-input-program";
        const bool cachePrimary = primaryWaits || primaryRetire || primaryCycle || primaryCycleInput || authoredRingMarker ||
            (argc == 10 && std::string_view(argv[9]) == "schedule-cache-primary-program");
        const bool primaryTX = cachePrimary || (argc == 10 && std::string_view(argv[9]) == "schedule-main-primary-program");
        const bool mainDelay = argc == 10 && std::string_view(argv[9]) == "schedule-main-raw511-program";
        const bool mainFx = argc == 10 && std::string_view(argv[9]) == "schedule-main-live-fx-program";
        const bool fullMain = primaryTX || mainDelay || mainFx ||
            (argc == 10 && std::string_view(argv[9]) == "schedule-main-bus-program");
        const MainBus mainBus=authoredRingMarker?MainBus::primaryCycleInputMarker:
                              primaryCycleInput?MainBus::primaryCycleInput:primaryCycle?MainBus::primaryCycle:
                              primaryRetire?MainBus::primaryRetire:primaryWaits?MainBus::primaryWaits:primaryTX?MainBus::primaryTransmit:
                              mainDelay?MainBus::raw511:mainFx?MainBus::liveFx:
                              fullMain?MainBus::full:mainInsert?MainBus::insertAndPostmix:
                              mainTail?MainBus::postmix:MainBus::none;
        const bool originalMain = mainBus!=MainBus::none || (argc == 10 && std::string_view(argv[9]) == "schedule-main-program");
        const bool hypersawProgram = argc == 10 && std::string_view(argv[9]) == "schedule-hypersaw-program";
        const bool activeCache = cachePrimary || (argc == 10 && std::string_view(argv[9]) == "schedule-cache-program");
        const bool physicalRing = argc == 10 && std::string_view(argv[9]) == "schedule-ring-program";
        const std::string_view variant=argc==10?argv[9]:"";
        const bool alternateSource=variant=="schedule-alternate-source-program";
        const bool splitSource=variant=="schedule-split-source-program";
        const bool selectedModel=variant.size()==16&&variant.substr(0,15)=="schedule-model-"&&
            variant.back()>='2'&&variant.back()<='7';
        const unsigned advancedFirst=hypersawProgram?1u:selectedModel?unsigned(variant.back()-'0'):0u;
        const bool programSchedule = originalMain || activeCache || physicalRing || alternateSource || splitSource || advancedFirst ||
            (argc == 10 && std::string_view(argv[9]) == "schedule-program");
        const bool retainedExtra = argc == 10 && std::string_view(argv[9]) == "schedule-retained-extra";
        const bool retainedSchedule = retainedExtra || (argc == 10 && std::string_view(argv[9]) == "schedule-retained");
        require(argc == 9 || transition || dualWavetable || ordinarySchedule || alternateSchedule || programSchedule || retainedSchedule,
                "usage: check LOADER BINDINGS PRIMARY METADATA LFO ENVELOPE NOISE MATRIX [transition|dual-wavetable|schedule-*]");
#else
        constexpr bool dualWavetable = false;
        constexpr bool activeCache = false;
        constexpr bool primaryTX = false;
        constexpr unsigned advancedFirst=0;
#ifdef VIRION_PHYSICAL_SOURCE_OWNER_CHECK
        const bool physicalSourceOwner = argc == 4 && std::string_view(argv[3]) == "physical-source-owner";
#else
        constexpr bool physicalSourceOwner = false;
#endif
        require(argc == 3 || physicalSourceOwner,
                "usage: check LOADER_SEED SOURCE_BINDINGS [physical-source-owner]");
#endif
        auto ref = std::make_unique<Reference>(activeCache,primaryTX);
        ref->seed(argv[1]);
        std::ifstream resource(argv[2], std::ios::binary);
        const std::vector<unsigned char> bytes{std::istreambuf_iterator<char>(resource), {}};
        const auto bindings = ti2::source_bindings::Resources::parse(bytes.data(), bytes.size());
        require(bool(bindings), "invalid firmware bindings resource");
        const unsigned firstModel=dualWavetable?2u:advancedFirst;
        prepareConstruction(*ref,firstModel,2);
#ifdef VIRION_COMPILED_WORK_ENGINE
        std::unique_ptr<NativeMemory> authenticated;
        if(programSchedule||retainedSchedule){
            authenticated=std::make_unique<NativeMemory>(*ref);
            const auto x=[&](unsigned at,int value){ref->put(MemArea_X,at,value);};
            // Authored gains from the original descriptor catalog as a
            // nontrivial, reproducible control and audio fixture.
            x(0x1f63,0x71000);
            const unsigned audioTemplate=fullMain?0x56525:mainTail?0x565a5:mainInsert?0x71200:
                                         originalMain?0x56523:0x71100;
            x(0x1f69,int(audioTemplate));
            if(mainFx){
                // Set the original 48-kHz words before lowering the active
                // XFade insert and Tape Free return into this MAIN graph.
                // The neutral MAIN fixture reserves only 0x6000 contiguous
                // words. The original Tape request needs a 32,766-word bank.
                x(0x53984,0x20000);
                const auto rate=ref->get(MemArea_X,0x4f05f);
                ref->put(MemArea_Y,0x45,rate);
                ref->put(MemArea_Y,0x43,ref->get(MemArea_X,0x4f05d));
                constexpr int byte=65536;
                x(0x5668e,2*byte);
                x(0x5668f,100*byte);
                x(0x56690,ti2::tape_delay::freeTimeWord(0,rate));
                x(0x56691,0);
                x(0x56694,64*byte);
                x(0x56695,64*byte);
                x(0x56696,64*byte);
                x(0x56697,0);
                x(0x56698,5*byte);
                x(0x56699,0); // XFade remains active at Mix zero.
                x(0x5669a,64*byte);
                x(0x5669b,24*byte);
                x(0x5669c,85*byte);
                x(0x5669d,64*byte);
                x(0x5669e,64*byte);
            }
            if(mainInsert){
                // Compile the two original MAIN ring drains and the original
                // postmix on a single continuation. The intervening full MAIN
                // effects graph has a separate strict admission case.
                unsigned at=audioTemplate;
                for(unsigned from=0x5652d;from<=0x56532;++from)x(at++,ref->get(MemArea_X,from));
                for(unsigned from=0x565a5;from<=0x565a6;++from)x(at++,ref->get(MemArea_X,from));
            }
            // P5EE65 has a null at control 0x400000. Exercise a nonzero
            // transfer so skipped control/audio visits cannot pass.
            x(0x6c000,0x180000);x(0x6c001,0x300000);
            for(unsigned node:{0x71000u,0x71100u}){
                x(node,0x5ee5f);x(node+1,0x6c000);x(node+2,0x6c001);
                x(node+3,node==0x71000?0x6c002:0x6c003);
                x(node+4,compiler::terminator);
            }
        }
#endif
        ref->resetRegisters();
        construction::Registers registers;
        registers.m.fill(0xffffff);
        auto plan = std::make_unique<construction::Plan>();
        require(plan->initialize(0x6f900, 0x100000), "native Plan is unavailable");
        auto journal = std::make_unique<ti2::wave_cache::Writes>();
        ti2::program_code::Programs programs;
        const auto read = [&](construction::Space area, unsigned address) -> std::optional<int> {
            if (address >= 0xc0000) return {};
            return ref->get(area == construction::Space::x ? MemArea_X : MemArea_Y, address);
        };
        const auto writable = [](unsigned address) { return address < 0xc0000; };
        const auto result = construction::process(construction::Phase::control5513D, *bindings,
                                                  *plan, registers, programs, read,
                                                  writable, writable, *journal);
        require(bool(result), "native P5513D metadata prediction rejected");
        ref->call(0x5513d);
        ref->runTo(returnPc);
        const auto master = ref->bits(MemArea_X, masterCell);
        const auto length = ref->bits(MemArea_X, lengthCell);
        require(journal->latest(masterCell) == int(master) &&
                    journal->latest(lengthCell) == int(length),
                "independent P5513D root or size mismatch");
        for (unsigned i = 0; i < length; ++i)
            require(journal->latest(master + i) == ref->get(MemArea_X, master + i),
                    "independent P5513D compiled record mismatch");
        auto& manifest = plan->graphs[1];
        require(manifest.sourceCount == 2 && manifest.sources[0].model == firstModel &&
                    manifest.sources[1].model == 2,
                "missing selected original source pair");
#ifdef VIRION_COMPILED_WORK_ENGINE
        if(!mainDelay)
#endif
            qualifyPhysicalBinding(*ref, master, length);
#ifdef VIRION_COMPILED_WORK_ENGINE
        if(programSchedule||retainedSchedule){
            ref->resetRegisters();
            construction::Registers audioRegisters;
            audioRegisters.m.fill(0xffffff);
            journal->clear();
            ti2::program_code::Programs audioPrograms;
            require(bool(construction::process(construction::Phase::audio55177,*bindings,*plan,
                        audioRegisters,audioPrograms,read,writable,writable,*journal)),
                    "native audio graph construction rejected");
            ref->call(0x55177);
            ref->runTo(returnPc);
            const auto root=ref->bits(MemArea_X,0x1f6a),size=ref->bits(MemArea_X,0x1f6b);
            if(originalMain)require(plan->graphs[2].nodeCount>1,"original MAIN graph did not emit an audio node");
            if(fullMain){
                const auto& graph=plan->graphs[2];
                for(unsigned i=0;i<graph.nodeCount;++i){
                    const auto& node=graph.nodes[i];
                    std::cout<<"node MAIN index="<<i<<" descriptor="<<std::hex<<node.descriptor
                             <<" constructor="<<node.constructor<<" runtime="<<node.runtime
                             <<" record="<<node.record<<std::dec<<" args="<<node.count<<'\n';
                }
            }
            require(journal->latest(0x1f6a)==int(root)&&journal->latest(0x1f6b)==int(size),
                    "actual audio graph root differs");
            for(unsigned i=0;i<size;++i)
                require(journal->latest(root+i)==ref->get(MemArea_X,root+i),
                        "actual audio graph record differs");
            if(mainDelay||mainFx){
                namespace storage=ti2::canonical_graph_storage;
                // Bind the physical ports for the retained graph in the
                // original builder's census-before-storage order.
                constexpr std::array phases{
                    std::pair{storage::Entry::controlCensus55196,0x55196u},
                    std::pair{storage::Entry::audioCensus551A2,0x551a2u},
                    std::pair{storage::Entry::controlStorage551AA,0x551aau},
                    std::pair{storage::Entry::audioStorage551C2,0x551c2u},
                };
                auto held=std::make_unique<NativeMemory>(*ref);
                const auto boundRead=[&](storage::Space bank,unsigned address)->std::optional<int>{
                    if(address>=0xc0000)return {};
                    return held->read(bank,address);
                };
                unsigned storageWrites=0;
                for(const auto& [phase,entry]:phases){
                    ref->resetRegisters();
                    auto candidate=readCallerRegisters(*ref);
                    journal->clear();
                    require(storage::process(phase,candidate,boundRead,*journal)==storage::Status::applied,
                            "native MAIN retained storage phase rejected");
                    held->publish(*journal);
                    storageWrites+=unsigned(journal->size());
                    ref->call(entry);
                    held->p[callPc]=ref->get(MemArea_P,callPc);
                    held->p[callPc+1]=ref->get(MemArea_P,callPc+1);
                    ref->runTo(returnPc);
                    const auto observed=readCallerRegisters(*ref);
                    require(observed.r==candidate.r&&observed.n==candidate.n&&observed.m==candidate.m&&
                            observed.x0==candidate.x0&&observed.x1==candidate.x1&&observed.y0==candidate.y0&&
                            observed.y1==candidate.y1&&observed.a==candidate.a&&observed.b==candidate.b,
                            "MAIN retained storage phase registers differ");
                    held->compare(*ref);
                }
                const auto& audio=plan->graphs[2];
                unsigned ports=0,tapePorts=0,xfadeCoefficients=0;
                for(unsigned i=0;i<audio.nodeCount;++i){
                    const auto& node=audio.nodes[i];
                    if(node.constructor==0x59666)++xfadeCoefficients;
                    if(node.constructor!=0x5c3d0)continue;
                    const auto output=ref->bits(MemArea_X,node.arguments+2);
                    require(output&&output<0xc0000,"MAIN Delay output was not physically bound");
                    ++ports;
                    tapePorts+=ref->bits(MemArea_X,node.arguments+1)==0x573a7;
                }
                require(ports-tapePorts==2&&tapePorts==(mainFx?1u:0u),
                        "expected the original MAIN Raw511 and selected Tape ports");
                require(!mainFx||xfadeCoefficients==1,"expected one active MAIN XFade coefficient node");
                std::cout<<"PASS MAIN original retained storage cpu/memory phases="<<phases.size()
                         <<" journal_stores="<<storageWrites<<" raw511_ports="<<ports-tapePorts
                         <<" tape_ports="<<tapePorts<<" xfade_coefficients="<<xfadeCoefficients
                         <<" exact_image_words="<<phases.size()*(held->p.size()+held->x.size()+held->y.size())<<'\n';
            }
            compareVoiceSchedule(*ref,*plan,master,length,argv+3,retainedSchedule?0x545fe:0xde0,
                                 authenticated.get(),retainedExtra,&*bindings,originalMain,firstModel,activeCache,physicalRing,
                                 alternateSource,splitSource,mainBus);
            return 0;
        }
        if(ordinarySchedule||alternateSchedule){
            compareVoiceSchedule(*ref,*plan,master,length,argv+3,ordinarySchedule?0xe8e:0x5443d);
            return 0;
        }
        if (transition) {
            prepareVoiceVisit(*ref);
            beginOriginalTransition(*ref);
            compareEngineWork(*ref, *plan, {master, ref->bits(MemArea_X, liveCell), length},
                              argv + 3, 0x543d0);
            return 0;
        }
#endif
        beginOriginalTransition(*ref);
        ref->runTo(workBodyPc);
        const auto live = ref->bits(MemArea_X, liveCell);
        require(ref->reg(Reg_R3) == live, "P543D0 did not dispatch live graph");
        qualifyConstruction(*ref, manifest, master, live, length);
        std::cout << "PASS original P5513D -> P543D0 before P0F59: "
                  << "master=" << std::hex << master << " live=" << live
                  << " initial_R3=" << ref->reg(Reg_R3) << std::dec
                  << " length=" << length << " oscillator_invocations=" << manifest.sourceCount
                  << " copy_exact=" << length << std::endl;
        qualifyPrefix(*ref, manifest, live);
#ifdef VIRION_PHYSICAL_SOURCE_OWNER_CHECK
        if (physicalSourceOwner) {
            qualifyRetainedSources<RetainedPhysicalMemory>(*ref, manifest, {master, live, length});
            return 0;
        }
#endif
        if (!dualWavetable) qualifyRetainedSources(*ref, manifest, {master, live, length});
        prepareVoiceVisit(*ref,firstModel);
        ref->resetRegisters();
        ref->reg(Reg_R3, live);
        ref->reg(Reg_R7, 0x4a800);
        ref->call(workBodyPc);
#ifdef VIRION_COMPILED_WORK_ENGINE
        compareEngineWork(*ref, *plan, {master, live, length}, argv + 3, workBodyPc, dualWavetable);
#else
        compareOriginalMixerPath(*ref, manifest, {master, live, length});
        checkOriginalReturn(*ref);
#endif
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
