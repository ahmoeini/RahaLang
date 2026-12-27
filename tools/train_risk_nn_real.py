#!/usr/bin/env python3
"""Stage 11 skeleton for effect-based Raha neural-network training.

This script reads JSONL effect data collected by ``raha --collect-data``.
It deliberately does not train, modify, or regenerate any neural-network
weights in stage 11. Real training is planned for a later stage after enough
labeled execution data has been collected.

Records are labeled when ``effect`` is not ``"none"``. Effects cover
in-interpreter events (guard, recover, leak, fatal) plus the Stage 13
operating-system effects (file_open, file_write, process_exec). New Stage 13
risk kinds are accepted with ``nn`` set to null and heuristic-only scores.
"""

import argparse
import json
import sys
from pathlib import Path

DEFAULT_INPUT = "raha_data.jsonl"
DEFAULT_MIN_LABELED_RECORDS = 50
FEATURE_COUNT = 16
LOOP_DEPTH_FEATURE_INDEX = 7
VALID_KINDS = {
    "array",
    "division",
    "dereference",
    "call",
    "goto",
    "alloc",
    "free",
    "autofree",
    "file_open",
    "file_write",
    "process_exec",
    "time",
    "env",
}
HEURISTIC_ONLY_KINDS = {"file_open", "file_write", "process_exec", "time", "env"}
VALID_ZONES = {"low", "boundary", "high"}
VALID_OUTCOMES = {"none", "guard", "recover", "leak", "fatal", "effect"}
RESERVED_FUTURE_EFFECT_PREFIXES = ("file_delete:", "network_connect:")


def build_parser():
    parser = argparse.ArgumentParser(
        description="Stage 11 effect-data training skeleton (does not modify weights)."
    )
    parser.add_argument(
        "input_path",
        nargs="?",
        help="JSONL data file produced by --collect-data (overrides --input)",
    )
    parser.add_argument(
        "--input",
        dest="input_option",
        default=None,
        help=f"JSONL data file produced by --collect-data (default: {DEFAULT_INPUT})",
    )
    parser.add_argument(
        "--min-records",
        type=int,
        default=DEFAULT_MIN_LABELED_RECORDS,
        help=f"minimum labeled records needed before real training "
        f"(default: {DEFAULT_MIN_LABELED_RECORDS})",
    )
    return parser


def validate_record(record, location):
    if not isinstance(record, dict):
        raise ValueError(f"{location}: record must be a JSON object")
    required = (
        "line",
        "function",
        "point",
        "kind",
        "features",
        "heuristic",
        "nn",
        "final",
        "zone",
        "outcome",
        "effect",
    )
    missing = [name for name in required if name not in record]
    if missing:
        raise ValueError(f"{location}: missing field(s): {', '.join(missing)}")

    line = record["line"]
    if not isinstance(line, int) or isinstance(line, bool) or line <= 0:
        raise ValueError(f"{location}: line must be a positive integer")
    if record["function"] is not None and not isinstance(record["function"], str):
        raise ValueError(f"{location}: function must be a string or null")
    for field in ("point", "kind", "zone", "outcome", "effect"):
        if not isinstance(record[field], str) or not record[field]:
            raise ValueError(f"{location}: {field} must be a non-empty string")

    features = record["features"]
    if not isinstance(features, list) or len(features) != FEATURE_COUNT:
        raise ValueError(
            f"{location}: features must be a list of {FEATURE_COUNT} integers"
        )
    for index, value in enumerate(features):
        if not isinstance(value, int) or isinstance(value, bool):
            raise ValueError(f"{location}: feature {index} must be an integer")
        if index == LOOP_DEPTH_FEATURE_INDEX:
            if not 0 <= value <= 3:
                raise ValueError(f"{location}: loop depth feature must be in 0..3")
        elif value not in (0, 1):
            raise ValueError(f"{location}: feature {index} must be 0 or 1")

    if record["kind"] not in VALID_KINDS:
        raise ValueError(f"{location}: unknown point kind '{record['kind']}'")
    for field in ("heuristic", "final"):
        value = record[field]
        if not isinstance(value, int) or isinstance(value, bool) or not 1 <= value <= 10:
            raise ValueError(f"{location}: {field} must be an integer from 1 to 10")
    if record["kind"] in HEURISTIC_ONLY_KINDS:
        if record["nn"] is not None:
            raise ValueError(
                f"{location}: nn must be null for heuristic-only kind '{record['kind']}'"
            )
        if record["final"] != record["heuristic"]:
            raise ValueError(f"{location}: final must equal heuristic for heuristic-only kinds")
    else:
        value = record["nn"]
        if not isinstance(value, int) or isinstance(value, bool) or not 1 <= value <= 10:
            raise ValueError(f"{location}: nn must be an integer from 1 to 10")
    if record["zone"] not in VALID_ZONES:
        raise ValueError(f"{location}: unknown zone '{record['zone']}'")
    if record["outcome"] not in VALID_OUTCOMES:
        raise ValueError(f"{location}: unknown outcome '{record['outcome']}'")

    effect = record["effect"]
    if effect != "none":
        prefix, separator, detail = effect.partition(":")
        if not separator or not prefix or not detail:
            raise ValueError(
                f"{location}: effect must be 'none' or '<class>:<detail>' with non-empty parts"
            )
    return record


def load_records(path):
    records = []
    with path.open("r", encoding="utf-8") as handle:
        for line_number, raw_line in enumerate(handle, start=1):
            if not raw_line.strip():
                continue
            location = f"{path}:{line_number}"
            try:
                record = json.loads(raw_line)
            except json.JSONDecodeError as error:
                raise ValueError(f"{location}: invalid JSON: {error.msg}") from error
            records.append(validate_record(record, location))
    return records


def train_real(records):
    """Train the risk network on effect-labeled records.

    TODO(later stage): implement deterministic training using only data from
    actual execution runs, preserving kRiskNnVersion until a separately
    approved change. This stage intentionally leaves the function unimplemented
    and must never modify src/risk_nn_weights.hpp.
    """
    raise NotImplementedError("real effect-based training is deferred to a later stage")


def main(argv=None):
    args = build_parser().parse_args(argv)
    if args.min_records < 1:
        print("error: --min-records must be at least 1", file=sys.stderr)
        return 2
    if args.input_path is not None and args.input_option is not None:
        print("error: specify the data file either positionally or with --input, not both",
              file=sys.stderr)
        return 2
    input_name = args.input_path or args.input_option or DEFAULT_INPUT
    path = Path(input_name)
    try:
        records = load_records(path)
    except OSError as error:
        print(f"error: cannot read data file '{path}': {error}", file=sys.stderr)
        return 2
    except ValueError as error:
        print(f"error: invalid data: {error}", file=sys.stderr)
        return 2

    labeled = [record for record in records if record["effect"] != "none"]
    print(f"read {len(records)} record(s); labeled (effect != 'none'): {len(labeled)}")
    if len(labeled) < args.min_records:
        print(
            f"insufficient data: {len(labeled)} labeled record(s), "
            f"need at least {args.min_records}; neural-network weights unchanged."
        )
        return 0

    print(
        f"TODO: enough labeled data ({len(labeled)} >= {args.min_records}), "
        "but real training is not implemented in stage 11; "
        "neural-network weights unchanged."
    )
    return 3


if __name__ == "__main__":
    sys.exit(main())
