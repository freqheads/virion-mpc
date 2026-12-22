"""Virion/TI2 effect Send discriminator, using a predeclared private plan.

This instrument adapter owns TI startup/control/readback policy. DSP Lab owns
subprocess execution, shared metrics, audio decoding and report provenance.
"""
import argparse
import json
from pathlib import Path
import subprocess

import numpy as np
from dsp_lab.campaign import completed_cases
from dsp_lab.provenance import sha256, toolchain, write_json
from dsp_lab.waveform import compare, read_wav
from dsp_lab.workspace import run_case
from bank import decode_single
from osc_filter_ablation import current_single
from reference_diagnostics import check_reference_log


def capture(plan, case):
    for key, digest in [("staged", "staged_sha256"),
                        ("reference_events", "reference_events_sha256"),
                        ("native_events", "native_events_sha256"),
                        ("expected_controls", "expected_controls_sha256")]:
        if sha256(case[key]) != case[digest]:
            raise ValueError("Changed planned input: " + key)
    output = Path(case["planned_output"])
    output.mkdir(parents=True, exist_ok=False)
    result = dict(id=case["id"], status="starting", original_executions=1,
                  native_executions=0, jobs_remaining=0, dsp_lab=toolchain())
    try:
        command = list(case["reference_command"])
        result["command"] = command
        log_path = output / "reference.log"
        with log_path.open("x") as log:
            process = run_case(command, stdout=log, stderr=subprocess.STDOUT,
                               timeout=180, check=False)
        result["returncode"] = process.returncode
        result["diagnostics"] = check_reference_log(log_path)
        notices = [line.strip() for line in log_path.read_text().splitlines()
                   if "mmu" in line.lower() or "fallback" in line.lower()]
        if process.returncode or notices != ["MemoryBuffer@213: MMU based DSP memory setup successful"]*2:
            raise ValueError("Unqualified original process/MMU diagnostics")
        staged = Path(case["staged"]).read_bytes()
        name, staged_raw = decode_single(staged)
        matched = current_single((output / "full-state.syx").read_bytes(), name)
        _, raw = decode_single(matched)
        expected = json.loads(Path(case["expected_controls"]).read_text())
        actual = {str(index): raw[int(index)] for index in expected}
        count=case.get("expected_control_count",plan["parameter_event_count"])
        if raw[0] != 12 or len(actual) != count or actual != expected or raw != staged_raw:
            result.update(actual_version=raw[0], actual_controls=actual,
                          payload_differences=[i for i,(a,b) in enumerate(zip(raw,staged_raw)) if a!=b])
            raise ValueError("Executed original current-program readback differs")
        (output / "matched.syx").write_bytes(matched)
        rate, audio = read_wav(output / "reference.wav")
        if rate != plan["rate"] or audio.shape != (plan["frames"],2) or not np.isfinite(audio).all():
            raise ValueError("Original audio geometry/finite check")
        result.update(status="qualified_original", actual_version=12,
                      actual_controls=actual, full_payload_matches=True,
                      audio_sha256=sha256(output / "reference.wav"),
                      regions={key: compare(audio[start:stop], audio[start:stop], rate)
                               for key,(start,stop) in plan["predeclared_regions"].items()})
    except BaseException as error:
        result.update(status="stopped_on_failure", error=repr(error))
        raise
    finally:
        result["artifacts"]={p.name:sha256(p) for p in output.iterdir()
                             if p.is_file() and p.name!="result.json"}
        write_json(output / "result.json", result)
    return dict(id=case["id"], result=str(output / "result.json"),
                sha256=sha256(output / "result.json"))


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--plan",type=Path,required=True)
    args=parser.parse_args();path=args.plan.resolve();plan=json.loads(path.read_text())
    if sha256(plan["reference_freeze"])!=plan["reference_freeze_sha256"]:
        raise ValueError("Changed reference freeze")
    freeze=json.loads(Path(plan["reference_freeze"]).read_text())
    if sha256(freeze["reference_path"])!=plan["reference_sha256"] or sha256(freeze["firmware_path"])!=plan["firmware_sha256"]:
        raise ValueError("Changed calibrated reference/firmware")
    summary=dict(status="running",plan_sha256=sha256(path),adapter_sha256=sha256(__file__),
                 completed=[],jobs_remaining=0)
    output=Path(plan["cases"][0]["planned_output"]).parent
    output.mkdir(parents=True,exist_ok=False)
    try:
        for start in range(0,len(plan["cases"]),2):
            summary["completed"].extend(completed_cases(lambda case:capture(plan,case),
                                                       plan["cases"][start:start+2],jobs=2))
            write_json(output/"summary.json",summary)
        summary["status"]="all_original_cases_qualified"
        by_id={row["id"]:row for row in summary["completed"]}
        zero_id=plan.get("zero_case_id","send000")
        repeat_id=plan.get("repeat_case_id","send000-repeat")
        zero=json.loads(Path(by_id[zero_id]["result"]).read_text())
        repeat=json.loads(Path(by_id[repeat_id]["result"]).read_text())
        summary["zero_repeat_audio_exact"]=zero["audio_sha256"]==repeat["audio_sha256"]
        if not summary["zero_repeat_audio_exact"]:
            raise ValueError("Original zero-send repeat differs; no law inference")
        rate,base=read_wav(output/zero_id/"reference.wav")
        comparisons=[]
        for case in plan["cases"]:
            _,other=read_wav(Path(case["planned_output"])/"reference.wav")
            changed=np.flatnonzero(np.any(base!=other,axis=1))
            comparisons.append(dict(id=case["id"],send_raw=case["send_raw"],
                first_changed_frame=int(changed[0]) if len(changed) else None,
                changed_frames=len(changed),
                regions={name:dict(metrics=compare(base[a:z],other[a:z],rate),
                                   byte_null=bool(np.array_equal(base[a:z],other[a:z])))
                         for name,(a,z) in plan["predeclared_regions"].items()}))
        summary["within_original_send_changes"]=comparisons
        summary["scope"]="Raw original within-engine send intervention; not a qualified pre-FX tap, native match, echo-free assumption or full TI2 effect port."
    except BaseException as error:
        summary.update(status="stopped_on_failure",error=repr(error))
        raise
    finally:
        write_json(output/"summary.json",summary)
    print(summary["status"])
    print([(r["id"],r["first_changed_frame"],r["regions"]["early_candidate"]["byte_null"])
           for r in summary["within_original_send_changes"]])


if __name__=="__main__":main()
