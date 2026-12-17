"""Bind the XO's Floating-Point Operator instances to AMD's bit-accurate C model."""
import json
from pathlib import Path
import sys
from zipfile import ZipFile

# The HLS instance names encode the operation. The XCI supplies the widths,
# optional AXI operands, clock enable and latency of each specialized instance.
operations = {
    "fadd": "xip_fpo_add_flt(&out, a, b);",
    "fsub": "xip_fpo_sub_flt(&out, a, b);",
    "faddfsub": "(opcode & 1 ? xip_fpo_sub_flt : xip_fpo_add_flt)(&out, a, b);",
    "fmul": "xip_fpo_mul_flt(&out, a, b);",
    "fdiv": "xip_fpo_div_flt(&out, a, b);",
    "fsqrt": "xip_fpo_sqrt_flt(&out, a);",
    "fexp": "xip_fpo_exp_flt(&out, a);",
    "dadd": "xip_fpo_add_d(&out, a, b);",
    "dmul": "xip_fpo_mul_d(&out, a, b);",
    "fpext": "xip_fpo_flttoflt_d_flt(&out, a);",
    "fptrunc": "xip_fpo_flttoflt_flt_d(&out, a);",
    "uitofp": "xip_fpo_fixtoflt_flt_uint(&out, a);",
    "sitofp": "xip_fpo_fixtoflt_flt_int(&out, a);",
    "hptosp": "out = static_cast<float>(a);",
    "sptohp": "out = static_cast<_Float16>(a);",
    "fcmp": """
    switch (opcode) {
    case 20: xip_fpo_equal_flt(&out,a,b); break;
    case 36: xip_fpo_greater_flt(&out,a,b); break;
    case 52: xip_fpo_greaterequal_flt(&out,a,b); break;
    case 12: xip_fpo_less_flt(&out,a,b); break;
    case 28: xip_fpo_lessequal_flt(&out,a,b); break;
    case 44: xip_fpo_notequal_flt(&out,a,b); break;
    case 4: xip_fpo_unordered_flt(&out,a,b); break;
    default: std::abort();
    }""",
}

cpp = ['''#include <floating_point_v7_1_bitacc_cmodel.h>
#include <cstdlib>
#include <cstdint>
#include <cstring>

template<class To, class From> To bits(From input) {
    static_assert(sizeof(To) == sizeof(From));
    To out;
    std::memcpy(&out, &input, sizeof(out));
    return out;
}

uint16_t flush_half(uint16_t h) { return (h & 0x7c00) ? h : h & 0x8000; }
''']
sv = []
fp_type = {16: "_Float16", 32: "float", 64: "double"}
with ZipFile(sys.argv[1]) as xo:
    for entry in sorted(xo.namelist()):
        if "/hdl/ip/" not in entry or not entry.endswith(".xci"):
            continue
        ip = json.loads(xo.read(entry))["ip_inst"]
        if ip["component_reference"] != "xilinx.com:ip:floating_point:7.1":
            raise ValueError(f"unsupported simulation IP {entry}")
        name = ip["xci_name"]
        op = name.split("_")[2]
        params = ip["parameters"]["model_parameters"]

        def parameter(key):
            return int(params[key][0]["value"])

        latency = parameter("C_LATENCY")
        ports = ["input aclk, aclken"] if parameter("C_HAS_ACLKEN") else []
        if bool(latency) != bool(ports):
            raise ValueError(f"unexpected clock enable for {name}")
        operands = []
        statements = []
        for channel in ("a", "b", "operation"):
            if channel != "a" and not parameter("C_HAS_" + channel.upper()):
                continue
            width = 8 if channel == "operation" else parameter("C_" + channel.upper() + "_WIDTH")
            ports += [f"input s_axis_{channel}_tvalid", f"input [{width-1}:0] s_axis_{channel}_tdata"]
            operands.append(f"s_axis_{channel}_tdata")
            arg = len(operands)
            if channel == "operation":
                statements.append(f"int opcode = raw{arg};")
            else:
                kind = {"uitofp": "uint32_t", "sitofp": "int32_t"}.get(op, fp_type[width])
                raw = f"uint{width}_t(raw{arg})"
                if width == 16:
                    raw = f"flush_half({raw})"
                statements.append(f"auto {channel} = bits<{kind}>({raw});")

        width = parameter("C_RESULT_WIDTH")
        wire_width = max(8, width)
        ports += ["output m_axis_result_tvalid", f"output [{wire_width-1}:0] m_axis_result_tdata"]
        routine = "evaluate_" + name
        result_type = "int" if width == 1 else fp_type[width]
        raw_result = "out" if width == 1 else f"bits<uint{width}_t>(out)"
        if width == 16:
            raw_result = f"flush_half({raw_result})"
        statements += [f"{result_type} out;", operations[op], f"return {raw_result};"]
        args = [f"uint64_t raw{i+1}" for i in range(len(operands))]
        cpp.append(f'extern "C" uint64_t {routine}({", ".join(args)}) {{\n'
                   + "\n".join("    " + s for s in statements) + "\n}")
        args = [f"longint unsigned raw{i+1}" for i in range(len(operands))]
        sv.append(f'module {name}({", ".join(ports)});')
        sv.append(f'import "DPI-C" pure function longint unsigned {routine}({", ".join(args)});')
        sv.append(f'wire [{wire_width-1}:0] value = {routine}({", ".join(operands)});')
        if latency:
            sv.append(f'''reg [{wire_width-1}:0] pipe[{latency}];
always @(posedge aclk) if (aclken) begin
    pipe[0] <= value;
    for (int i=1; i<{latency}; ++i) pipe[i] <= pipe[i-1];
end
assign m_axis_result_tdata = pipe[{latency-1}];''')
        else:
            sv.append("assign m_axis_result_tdata = value;")
        # HLS drives all operand TVALIDs high and uses the scheduled result.
        sv.append("assign m_axis_result_tvalid = 1;\nendmodule")
Path("fp.cpp").write_text("\n".join(cpp))
Path("fp.sv").write_text("\n".join(sv))
