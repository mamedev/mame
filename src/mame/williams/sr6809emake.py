#!/usr/bin/env python3
# license:BSD-3-Clause
# copyright-holders:Andrew Silverman
"""Generate the Star Rider main and sound 6809E instruction bodies.

Uses the tree's BSD-licensed m6809make.py and instruction lists without
modifying them.  The output retains their Nathan Woods/Olivier Galibert
attribution.  No game program or asset is an input.

From the source root, for example:
  python src/mame/williams/sr6809emake.py --source-root . --line-endings lf \
      --check src/mame/williams/sr6809e.hxx
  python src/mame/williams/sr6809emake.py --source-root . --line-endings lf \
      --target sound --check src/mame/williams/sr6809e_sound.hxx
Use --output in place of --check to regenerate either file.

Line endings are explicit because --check compares bytes, not normalized text.
"""

import argparse
import hashlib
from pathlib import Path
import re
import subprocess
import sys
import tempfile


NOTICE = (
    "// license:BSD-3-Clause\n"
    "// copyright-holders:Nathan Woods, Olivier Galibert, Andrew Silverman\n"
    "// Generated from MAME's 6809 instruction descriptions.\n"
)


def replace_once(text, old, new, description):
    if text.count(old) != 1:
        raise ValueError("instruction source changed: " + description)
    return text.replace(old, new)


def prepare_list(name, text, target):
    def split(match):
        indent, argument = match.groups()
        if argument.strip() == "1":
            return match.group(0)
        return (
            f"{indent}m_vma_remaining = ({argument});\n"
            f"{indent}while (m_vma_remaining > 0)\n"
            f"{indent}{{\n"
            f"{indent}\t--m_vma_remaining;\n"
            f"{indent}\t@dummy_vma(1);\n"
            f"{indent}\t;\n"
            f"{indent}}}"
        )

    if target == "main":
        text = re.sub(r"(?m)^([\t ]*)@dummy_vma\((.*)\);", split, text)

    # An @ in MAME's list language emits a budget check after the operation.
    # The FIFO can end a slice during an operand read, so it needs a continuation
    # before the next bus operation. The main CPU also uses these boundaries.
    # Keep them in the driver's temporary input copies. MAME uses m6809.lst
    # for stock 6809 variants and shares base6x09.lst with HD6309 and Konami.
    # Local generation preserves those cores' timing and saved continuation IDs.
    if name == "base6x09.lst":
        # The 16-bit register unary instructions belong to the HD6309.
        start = text.index("\nNEG16:\n")
        end = text.index("\nSUB8:\n", start)
        labels = re.findall(r"(?m)^([A-Z0-9]+):$", text[start:end])
        if labels != ["NEG16", "LSR16", "ROR16", "ASR16", "ASL16", "ROL16",
                      "DEC16", "INC16", "TST16", "CLR16"]:
            raise ValueError("shared CPU unary instruction range changed")
        text = text[:start] + text[end:]
        if target == "main":
            text = replace_once(
                text,
                "\t@dummy_read_opcode_arg(0);\n\n\tm_syncack_write_func(1);",
                "\t@sync_execute();",
                "SYNC acknowledge boundary",
            )
        for operator in ("|=", "&="):
            old = "\tm_cc " + operator + " read_operand();"
            text = replace_once(text, old, "\t@" + old[1:], "CC operand boundary")
    if name == "m6809.lst":
        # MAIN falls through to the first dispatch; no instruction jumps here.
        text = replace_once(text, "DISPATCH01:\n", "", "first dispatch label")
        text = replace_once(
            text,
            "\tm_temp.b.h = read_operand(0);\n\twrite_memory(m_pc.w++, regop16().b.l);",
            "\t@m_temp.b.h = read_operand(0);\n\twrite_memory(m_pc.w++, regop16().b.l);",
            "XST16 operand boundary",
        )
        # Store the operand across a return from the generated dispatcher.
        for instruction in ("EXG", "TFR"):
            old = instruction + ":\n\t{\n\t\tuint8_t param = read_opcode_arg();"
            new = (
                instruction + ":\n\t@m_temp.b.l = read_opcode_arg();\n"
                "\t{\n\t\tuint8_t param = m_temp.b.l;"
            )
            text = replace_once(text, old, new, instruction + " saved operand")
    return text


def generate(source_root, target="main"):
    cpu = source_root / "src/devices/cpu/m6809"
    generator = cpu / "m6809make.py"
    if not generator.is_file():
        raise ValueError("missing instruction generator: " + str(generator))
    inputs = {}
    for name in ("m6809.lst", "base6x09.lst"):
        text = (cpu / name).read_text(encoding="utf-8")
        includes = re.findall(r'^#include\s+"([^"]+)"', text, re.MULTILINE)
        expected = ["base6x09.lst"] if name == "m6809.lst" else []
        if includes != expected:
            raise ValueError("instruction include dependencies changed: " + name)
        inputs[name] = prepare_list(name, text, target)

    # Only these two transformed lists are temporary. Shared CPU inputs and
    # the ordinary CPU generator remain untouched.
    with tempfile.TemporaryDirectory(prefix="sr6809e-") as directory:
        work = Path(directory)
        for name, text in inputs.items():
            with (work / name).open("w", encoding="utf-8", newline="\n") as output:
                output.write(text)
        result = subprocess.run(
            [sys.executable, generator.as_posix(), (work / "m6809.lst").as_posix()],
            capture_output=True, text=True, encoding="utf-8", check=True,
        )
    generated = result.stdout
    if target == "sound":
        # The stock batch budget and SYNC behavior apply to the sound CPU.
        replacements = (("m_free_run", "m_sound_free_run"),)
    else:
        replacements = (
            ("m_icount <= 0", "m_icount <= m_step_limit"),
            ("m_free_run", "m_external_free_run"),
            ("debugger_instruction_hook", "edge_debugger_instruction_hook"),
            ("debugger_exception_hook", "edge_debugger_exception_hook"),
            ("m_lic_func", "lic_pending_w"),
            ("eat_remaining();", "eat(1);"),
            ("while(!m_nmi_asserted && !m_firq_line && !m_irq_line)", "while(!sync_request())"),
            ("m_syncack_write_func(0)", "sync_acknowledge(false)"),
        )
    for old, new in replacements:
        if old not in generated:
            raise ValueError("generator output changed: missing " + old)
        generated = generated.replace(old, new)
    # Keep generated alignment spaces independent of tab-stop policy.
    # Leading tabs still express C++ block indentation.
    lines = []
    for line in generated.splitlines():
        prefix = re.match(r"[ \t]*", line).group()
        column = len(prefix.expandtabs(4))
        body = line[len(prefix):]
        aligned = (" " * column + body).expandtabs(4)[column:]
        lines.append(prefix + aligned)
    return NOTICE + "\n".join(lines).rstrip("\n") + "\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source-root", type=Path, default=Path(__file__).resolve().parents[3])
    parser.add_argument("--target", choices=("main", "sound"), default="main")
    parser.add_argument("--line-endings", choices=("lf", "crlf"), required=True)
    destination = parser.add_mutually_exclusive_group(required=True)
    destination.add_argument("--output", type=Path)
    destination.add_argument("--check", type=Path)
    parser.add_argument("--expect-sha256", help="require this output digest before writing/checking")
    args = parser.parse_args()
    root = args.source_root.resolve()
    try:
        if args.output:
            target = args.output.resolve()
            shared = (root / "src/devices/cpu/m6809").resolve()
            if target == shared or shared in target.parents:
                raise ValueError("output must not modify the shared CPU directory")
        text = generate(root, args.target)
        if args.line_endings == "crlf":
            text = text.replace("\n", "\r\n")
        data = text.encode("utf-8")
        digest = hashlib.sha256(data).hexdigest()
        if args.expect_sha256 and digest != args.expect_sha256.lower():
            raise ValueError("unexpected output SHA256: " + digest)
        if args.check:
            if args.check.read_bytes() != data:
                raise ValueError("generated output differs from " + str(args.check))
            print("Byte-identical: " + digest)
        else:
            args.output.write_bytes(data)
            print("Wrote " + str(args.output) + ": " + digest)
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        parser.exit(1, str(error) + "\n")


if __name__ == "__main__":
    main()
