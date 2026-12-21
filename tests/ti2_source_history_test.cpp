#include "virion/ti2_source_history.hpp"
#include "allocation_probe.hpp"
#include <cstdlib>
#include <fstream>
#include <iostream>
namespace {
using namespace virion::ti2;
void check(bool value, const char* text) {
    if (!value) { std::cerr << text << '\n'; std::exit(1); }
}
void authored() {
    SourceHistoryCache cache;
    SourceHistoryLookup result;
    check(cache.words() == SourceHistoryCache::Words{}, "cold cache is empty");
    check(cache.lookup(42, result) && !result.hit && cache.words()[0] == 2,
          "cold miss advances counter and supplies no captured payload");
    SourceHistoryPayload payload{{11, 22, 33}};
    unsigned selected = 99;
    check(cache.store(42, payload, selected) && selected == 0 && cache.words()[0] == 1,
          "save uses first strictly smallest age");
    check(cache.lookup(42, result) && result.hit && result.entry == 0 &&
          result.payload.words == payload.words && cache.words()[0] == 3 && cache.words()[1] == 0,
          "hit restores three words and clears eligibility");
    check(cache.lookup(42, result) && !result.hit, "consumed entry does not hit again");
    auto words = SourceHistoryCache::Words{};
    for (unsigned i = 0; i < SourceHistoryCache::entryCount; ++i) words[2 + i * 5] = 42;
    words[1] = 0xffffff; words[6] = 5; words[11] = 5;
    words[16] = 0x800000; words[21] = 9; words[26] = 9;
    words[8] = 77; words[9] = 88; words[10] = 99;
    check(cache.setWords(words) && cache.lookup(42, result) && result.hit && result.entry == 4,
          "largest positive signed age wins; equal ages retain earlier entry");
    for (unsigned i = 3; i < SourceHistoryCache::entryCount; ++i) words[1 + i * 5] = 0;
    check(cache.setWords(words) && cache.lookup(42, result) && result.entry == 1 &&
          result.payload.words == std::array<uint32_t, 3>{77, 88, 99},
          "lookup restores exactly the selected three-word payload");
    check(cache.setWords(words) && cache.store(7, payload, selected) && selected == 0,
          "negative signed age is older than zero");
    auto before = cache.words(); result.hit = true; result.entry = 77;
    check(!cache.lookup(0x1000000, result) && cache.words() == before && result.hit && result.entry == 77,
          "invalid lookup preserves outputs and cache");
    check(!cache.store(0x1000000, payload, selected) && cache.words() == before,
          "invalid save key preserves state");
    payload.words[2] = 0x1000000;
    check(!cache.store(42, payload, selected) && cache.words() == before,
          "invalid payload preserves state");
    words[2] = 0x1000000;
    check(!cache.setWords(words) && cache.words() == before, "invalid warm state rejected atomically");
    words.fill(0);
    for (unsigned i = 0; i < SourceHistoryCache::entryCount; ++i) words[1 + i * 5] = 128;
    payload.words[2] = 33;
    check(cache.setWords(words) && cache.store(1, payload, selected) && selected == 0,
          "original MOVE immediate allows positive ages above127");
    for (unsigned i = 0; i < SourceHistoryCache::entryCount; ++i) words[1 + i * 5] = 0x7effff;
    check(cache.setWords(words) && cache.store(1, payload, selected) && selected == 0,
          "last positive age below expanded limit is eligible");
    for (unsigned i = 0; i < SourceHistoryCache::entryCount; ++i) words[1 + i * 5] = 0x7f0000;
    check(cache.setWords(words), "authored unavailable cache state"); before = cache.words(); selected = 99;
    payload.words[2] = 33;
    check(!cache.store(1, payload, selected) && selected == 99 && cache.words() == before,
          "unsupported save candidate rejects without mutation");
    words.fill(0); words[0] = 0xffffff;
    check(cache.setWords(words) && cache.lookup(42, result) && cache.words()[0] == 1,
          "negative counter adds two signed word units");
    for (const auto endpoint : {0x7ffffeu, 0x7fffffu}) {
        words.fill(0); words[0] = endpoint;
        check(cache.setWords(words) && cache.lookup(42, result) && cache.words()[0] == 0x7fffff,
              "lookup counter saturates at positive endpoint");
    }
    words.fill(0); words[0] = 0x800000;
    check(cache.setWords(words) && cache.store(42, payload, selected) &&
          cache.words()[0] == 0x800000 && cache.words()[1] == 0x800000,
          "store counter and saved age saturate at negative endpoint");
    cache.clear(); check(cache.words() == SourceHistoryCache::Words{}, "clear resets all81 words");
    allocation_probe::allocations = 0; allocation_probe::trackAllocations = true;
    for (unsigned i = 0; i < 1000; ++i) {
        check(cache.lookup(42, result), "allocation probe lookup");
        check(cache.store(42, payload, selected), "allocation probe store");
    }
    allocation_probe::trackAllocations = false;
    check(!allocation_probe::allocations, "cache operations allocate nothing");
}
void replay(const char* path) {
    std::ifstream file(path); check(bool(file), "open actual component replay");
    unsigned count = 0; char operation = 0;
    while (file >> operation) {
        uint32_t key = 0; unsigned expectedHit = 0, expectedEntry = 0;
        SourceHistoryCache::Words before{}, after{}; SourceHistoryPayload payload;
        file >> key >> expectedHit >> expectedEntry;
        for (auto& v : before) file >> v;
        for (auto& v : after) file >> v;
        for (auto& v : payload.words) file >> v;
        check(bool(file), "actual replay row complete");
        SourceHistoryCache cache; check(cache.setWords(before), "actual before state valid");
        if (operation == 'L') {
            SourceHistoryLookup result;
            check(cache.lookup(key, result) && result.hit == bool(expectedHit), "actual lookup hit state");
            if (result.hit) check(result.entry == expectedEntry && result.payload.words == payload.words,
                                  "actual lookup restores exact payload");
        } else {
            check(operation == 'S', "known replay operation"); unsigned selected = 99;
            check(cache.store(key, payload, selected) && selected == expectedEntry, "actual save selection");
        }
        check(cache.words() == after, "entire81-word actual transition matches"); ++count;
    }
    check(file.eof() && count == 18, "all18 actual cache transitions replayed");
    std::cout << "actual cache transitions=" << count << '\n';
}
}
int main(int argc, char** argv) {
    check(argc <= 2, "optional actual component replay path"); authored();
    if (argc == 2) replay(argv[1]);
    std::cout << "source-history component checks passed\n";
}
