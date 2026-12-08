#!/usr/bin/env python3
#
import argparse
import re
import sys
from pathlib import Path

def parse_sv_to_rdl(sv_path: Path, rdl_path: Path) -> None:
    if not sv_path.is_file():
        sys.exit(f"Error: Input file not found -> '{sv_path}'")

    code = sv_path.read_text(encoding="utf-8")

    # Extract Addresses and Reset Values
    addrs = dict(re.findall(
        r"localparam\s+logic\s+\[7:0\]\s+MR_ADDR_(MR\d+)\s*=\s*8'h([0-9a-fA-F]+);", code
    ))
    resets = dict(re.findall(
        r"localparam\s+logic\s+\[7:0\]\s+MR_RST_(MR\d+)\s*=\s*8'h([0-9a-fA-F]+);", code
    ))

    # Extract Structs with Access Tag
    struct_pattern = re.compile(
        r"//\s*(MR\d+):\s*([^\n]*?)\s*\(Access:\s*(RO|RW|WO)[^)]*\)\s*"
        r"typedef\s+struct\s+packed\s*\{([^}]*)\}\s*(mr\d+_t)\s*;",
        re.DOTALL
    )

    matches = struct_pattern.findall(code)
    if not matches:
        sys.exit(f"Error: No matching 'typedef struct packed' definitions found in '{sv_path}'.")

    pkg_match = re.search(r"package\s+(\w+)\s*;", code)
    map_name = pkg_match.group(1).replace("_pkg", "_map") if pkg_match else "lpddr5_mr_map"

    rdl_lines = [
        f"// Auto-generated from {sv_path.name}",
        f"addrmap {map_name} {{",
        "  default regwidth = 8;",
        "  default accesswidth = 8;\n",
    ]

    errors = []
    parsed_count = 0

    for mr_name, desc, access, body, struct_type in matches:
        if mr_name not in addrs:
            errors.append(f"{mr_name} ({struct_type}): Missing MR_ADDR_{mr_name} parameter.")
            continue

        addr = addrs[mr_name]
        rst = int(resets.get(mr_name, "00"), 16)
        rdl_acc_map = {"RO": "r", "RW": "rw", "WO": "w"}
        sw_acc = rdl_acc_map[access]
        hw_acc = "rw" if sw_acc == "r" else "r"

        bit_pos = 7
        total_bits = 0
        fields_rdl = []

        for raw_line in body.strip().splitlines():
            line = raw_line.split("//")[0].strip()
            if not line:
                continue

            m = re.match(r"^logic\s*(?:\[(\d+):(\d+)\])?\s*(\w+)\s*;$", line)
            if not m:
                errors.append(f"{mr_name} ({struct_type}): Unrecognized field syntax -> '{line}'")
                continue

            msb_w, lsb_w, field_name = m.groups()
            if msb_w is not None:
                msb_i, lsb_i = int(msb_w), int(lsb_w)
                if msb_i < lsb_i:
                    errors.append(f"{mr_name}.{field_name}: Invalid bit range [{msb_i}:{lsb_i}].")
                    continue
                width = msb_i - lsb_i + 1
            else:
                width = 1

            total_bits += width
            lsb = bit_pos - width + 1
            msb = bit_pos
            bit_pos -= width

            if field_name.startswith("rsvd"):
                continue

            field_rst = (rst >> lsb) & ((1 << width) - 1)
            fields_rdl.append(
                f"    field {{ sw = {sw_acc}; hw = {hw_acc}; }} "
                f"{field_name}[{msb}:{lsb}] = {width}'h{field_rst:x};"
            )

        # Validate exact 8-bit register width
        if total_bits != 8:
            errors.append(
                f"{mr_name} ({struct_type}): Expected 8 bits total, but got {total_bits} bits."
            )
            continue

        # 4. Skip entirely reserved registers
        if not fields_rdl:
            print(f"Skipping {mr_name} @ 0x{addr} (all 8 bits reserved)")
            continue

        rdl_lines.append("  reg {")
        rdl_lines.append(f"    name = \"{mr_name}: {desc.strip()}\";")
        rdl_lines.extend(fields_rdl)
        rdl_lines.append(f"  }} {mr_name} @ 0x{addr};\n")
        parsed_count += 1

    if errors:
        print("Validation Failed:", file=sys.stderr)
        for err in errors:
            print(f"  - {err}", file=sys.stderr)
        sys.exit(1)

    rdl_lines.append("};")

    # Create output directories automatically if they don't exist
    rdl_path.parent.mkdir(parents=True, exist_ok=True)
    rdl_path.write_text("\n".join(rdl_lines) + "\n", encoding="utf-8")
    print(f"Success: Validated {len(matches)} structs and wrote {parsed_count} registers to '{rdl_path}'.")

def main() -> None:
    parser = argparse.ArgumentParser(
        description="Convert a SystemVerilog LPDDR5/5X Mode Register package into SystemRDL."
    )
    parser.add_argument(
        "sv_file",
        type=Path,
        help="Relative or absolute path to the input .sv package file (e.g., rtl/pkg/lpddr5_mr_pkg.sv)",
    )
    parser.add_argument(
        "-o", "--output",
        type=Path,
        default=None,
        help="Output .rdl file path (defaults to the input filename with a .rdl extension in the current directory)",
    )

    args = parser.parse_args()
    sv_path = args.sv_file.resolve()
    rdl_path = args.output if args.output else Path(f"{sv_path.stem}.rdl")

    parse_sv_to_rdl(sv_path, rdl_path)

if __name__ == "__main__":
    main()
