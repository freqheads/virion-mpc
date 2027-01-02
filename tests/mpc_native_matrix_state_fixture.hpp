// Included by the maintained MPC adapter test after its host helpers.
void testNativeMatrixOriginalState() {
    auto* effect=createVirionEffect(nullptr);check(effect,"native matrix state uses the real host facade");
    auto& plugin=*static_cast<Virion*>(effect->object);
    const bool compact=effect->numParams<kParamCount;
    plugin.internalSetSampleRate(48000);plugin.internalSetBlockSize(32);plugin.internalResume();
    std::array<float,32> left{},right{};float* outputs[]{left.data(),right.data()};
    const auto process=[&] {
        allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
        mpc::detail::processReplacing(effect,nullptr,outputs,32);
        allocation_probe::trackAllocations=false;
        check(!allocation_probe::allocations && plugin.ready(),"matrix edits process without allocation or missing-resource substitution");
    };
    const auto write=[&](int index,float plain) {
        const int physical=plugin.hostParameter(index);check(physical>=0,"matrix edits use published controls");
        effect->setParameter(effect,physical,plugin.param(index).toNormalised(plain));
    };
    // Independent expected layout from the published v12 Single map.
    constexpr std::array<unsigned,6> sourceOrdinals{{192,195,200,231,234,237}};
    constexpr std::array<std::array<unsigned,3>,6> destinationOrdinals{{
        {{193,346,348}},{{196,198,350}},{{201,203,205}},
        {{232,352,354}},{{235,356,358}},{{238,360,362}}
    }};
    const auto originalIndex=[&](unsigned ordinal) {
        return indexOf(plugin,("ti2OriginalRaw"+std::to_string(ordinal)).c_str());
    };
    std::array<int,6> originalSources{};
    std::array<std::array<int,3>,6> originalDestinations{},originalAmounts{};
    for(size_t row=0;row<6;++row) {
        originalSources[row]=originalIndex(sourceOrdinals[row]);
        for(size_t leg=0;leg<3;++leg) {
            originalDestinations[row][leg]=originalIndex(destinationOrdinals[row][leg]);
            originalAmounts[row][leg]=originalIndex(destinationOrdinals[row][leg]+1);
        }
    }
    // Fully declared synthetic state, not a purported Init Single or a capture.
    auto patch=virion::presets::make("init");
    patch.ti2OriginalParameters.present=true;patch.ti2OriginalParameters.values[0]=12;
    for(const auto& row:destinationOrdinals)for(const auto ordinal:row)
        patch.ti2OriginalParameters.values[ordinal+1]=64;
    auto values=valuesForPatch(patch);values[kEngineThreadIndex]=0;
    loadPatchFixture(plugin,values);plugin.reset();process();
    unsigned gestures=0;
    for(size_t row=0;row<6;++row) {
        const auto& raw=kTIRawMatrixSlots[row];const auto& ui=kTIMatrixSlots[row];
        for(size_t option=0;option<kTIMatrixSourceCodes.size();++option) {
            write(ui.source.input,float(option));
            const int expected=int(kTIMatrixSourceCodes[option]);
            check(plugin.getInt(raw.source)==expected && plugin.getInt(originalSources[row])==expected,
                  "every source gesture immediately mirrors its original TI2 byte");
            ++gestures;
        }
        write(ui.source.input,0);
        for(size_t leg=0;leg<3;++leg) {
            for(size_t option=0;option<kTIMatrixDestinationCodes.size();++option) {
                write(ui.destinations[leg].input,float(option));
                const int expected=int(kTIMatrixDestinationCodes[option]);
                check(plugin.getInt(raw.destinations[leg])==expected &&
                      plugin.getInt(originalDestinations[row][leg])==expected,
                      "every destination gesture immediately mirrors its original TI2 byte");
                ++gestures;
            }
            for(int amount=-64;amount<=63;++amount) {
                const int destination=plugin.getInt(raw.destinations[leg]);
                write(ui.amounts[leg],float(amount));
                check(plugin.getInt(raw.amounts[leg])==amount && plugin.getInt(originalAmounts[row][leg])==amount+64 &&
                      plugin.getInt(raw.destinations[leg])==destination &&
                      plugin.getInt(originalDestinations[row][leg])==destination,
                      "all 128 amount positions update only depth and preserve the destination");
                ++gestures;
            }
        }
    }
    process();
    const auto coherent=[&] {
        const auto& audible=plugin.audiblePatch();
        for(size_t row=0;row<6;++row) {
            const auto& raw=kTIRawMatrixSlots[row];const auto& route=audible.tiModulation.slots[row];
            check(audible.ti2OriginalParameters.values[sourceOrdinals[row]]==plugin.getInt(originalSources[row]) &&
                  route.source==plugin.getInt(raw.source),"the active Patch retains the exact source identity");
            for(size_t leg=0;leg<3;++leg)
                check(route.destinations[leg]==plugin.getInt(raw.destinations[leg]) &&
                      route.amounts[leg]==plugin.getInt(raw.amounts[leg]) &&
                      audible.ti2OriginalParameters.values[destinationOrdinals[row][leg]]==route.destinations[leg] &&
                      audible.ti2OriginalParameters.values[destinationOrdinals[row][leg]+1]==int(route.amounts[leg])+64,
                      "all 18 active routes agree with their original bytes");
        }
    };
    coherent();
    auto saved=plugin.internalSaveState();
    plugin.set(kTIRawMatrixSlots[5].amounts[2],-9);
    check(plugin.internalLoadState(saved.data(),saved.size()),"matrix endpoint state reloads");process();coherent();
    check(plugin.getInt(kTIRawMatrixSlots[5].amounts[2])==63 && plugin.getInt(originalAmounts[5][2])==127,
          "the positive depth endpoint recalls without conversion or snapback");

    // Unsupported original source bytes survive bulk replay and save. Amount
    // and destination are independent original receivers: editing depth must
    // preserve the selected destination, including terminal ordinal127.
    constexpr unsigned retainedDestination=127;
    check(virion::hasTIMatrixDestination(retainedDestination),"the retained destination has a registered original identity");
    values=valuesForPatch(plugin.audiblePatch());
    values[size_t(originalSources[0])]=127;
    values[size_t(kTIRawMatrixSlots[0].source)]=0;
    values[size_t(originalDestinations[0][0])]=float(retainedDestination);
    values[size_t(kTIRawMatrixSlots[0].destinations[0])]=float(retainedDestination);
    loadPatchFixture(plugin,values);plugin.reset();process();
    check(plugin.getInt(originalSources[0])==127 && plugin.getInt(originalDestinations[0][0])==int(retainedDestination),
          "bulk readback preserves the unsupported original source and selected destination");
    write(kTIMatrixSlots[0].amounts[0],-24);
    check(plugin.getInt(originalSources[0])==127 && plugin.getInt(originalDestinations[0][0])==int(retainedDestination) &&
          plugin.getInt(kTIRawMatrixSlots[0].destinations[0])==int(retainedDestination) && plugin.getInt(originalAmounts[0][0])==40,
          "an amount gesture preserves source/destination identities and writes the original signed depth byte");
    saved=plugin.internalSaveState();
    check(plugin.internalLoadState(saved.data(),saved.size()),"unsupported matrix state reloads");process();
    check(plugin.getInt(originalSources[0])==127 && plugin.getInt(originalDestinations[0][0])==int(retainedDestination),
          "the unsupported source and selected destination survive a save and processed recall");

    const auto queueChoice=[&](int target,int cursor) {
        const int open=kChoiceOpenForParameter[size_t(target)];
        const auto& binding=kChoicePanelBindings[size_t(kChoicePanelForControl[size_t(open)])];
        write(open,1);write(compact?kSharedChoiceCursor:binding.cursor,float(cursor));
        const int option=plugin.getInt(binding.cursor);
        const int confirm=compact?kSharedChoiceConfirm:binding.confirm;
        write(confirm,plugin.getBool(confirm)?0.f:1.f);
        check(plugin.choiceCommandsPending(),"a real host confirmation remains queued until processing");
        return option;
    };
    for(const bool source:{false,true}) {
        const int target=source?kTIMatrixSlots[0].source.input:kTIMatrixSlots[0].destinations[0].input;
        const int original=source?originalSources[0]:originalDestinations[0][0];
        const int before=plugin.getInt(original);
        const int option=queueChoice(target,0);
        const int expected=int(source?kTIMatrixSourceCodes[size_t(option)]:kTIMatrixDestinationCodes[size_t(option)]);
        check(plugin.getInt(original)==before,"saving queued intent never changes live matrix input");
        saved=plugin.internalSaveState();
        check(plugin.getInt(original)==before,"save-time projection is read-only");
        check(plugin.internalLoadState(saved.data(),saved.size()),"queued native selector state reloads before audio");
        process();
        check(plugin.getInt(original)==expected && plugin.getInt(originalAmounts[0][0])==40,
              "queued selector recall writes its original byte while preserving amount");
    }
    // Clearing a whole row is an explicit edit to all seven original fields.
    plugin.set(originalSources[0],127);
    if(compact) {
        check(plugin.getBool(kSharedChoiceOpen),"compact state restores the saved browsing picker");
        write(kTIMatrixClearCommand,1);write(kTIMatrixClearCommand,8);
        check(plugin.getInt(originalSources[0])==127 && !plugin.getBool(kTIMatrixClearPending),
              "a row behind the open picker cannot be cleared");
        write(kSoftDestinationPickerCommand,5);
        check(!plugin.getBool(kSharedChoiceOpen),"the normal Cancel action closes the restored matrix picker");
    }
    write(kTIMatrixClearCommand,1);write(kTIMatrixClearCommand,8);
    check(plugin.getInt(originalSources[0])==0,"row clear explicitly replaces an unsupported original source");
    for(size_t leg=0;leg<3;++leg)
        check(plugin.getInt(originalDestinations[0][leg])==0 && plugin.getInt(originalAmounts[0][leg])==64,
              "row clear writes original Off destinations and neutral depth64");
    process();coherent();
    // No edit is allowed to synthesize original provenance for portable state.
    plugin.set(kTIOriginalCharacterPresentIndex,0);
    const int untouched=plugin.getInt(originalAmounts[0][0]);
    write(kTIMatrixSlots[0].amounts[0],23);process();
    check(!plugin.getBool(kTIOriginalCharacterPresentIndex) && plugin.getInt(originalAmounts[0][0])==untouched &&
          !plugin.audiblePatch().ti2OriginalParameters.present,"portable matrix edits retain absent original provenance");
    effect->dispatcher(effect,effClose,0,0,nullptr,0);
    std::cout<<"PASS: "<<gestures<<" native matrix gestures, all 18 original routes, endpoint/queued recall, unsupported state, row clear and absent provenance\n";
}
