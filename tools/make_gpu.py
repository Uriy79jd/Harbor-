#!/usr/bin/env python3
"""Writes both sides of the graphics driver from the official OpenGL ES 3.0 header: guest/driver/gles_calls.inc, which packs the arguments of
each function and calls the kernel, and runtime/harbor_gpu_calls.inc, which unpacks them and calls the phone's own function of that name."""
import os, re
here = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
text = open(os.path.join(here, "guest/include/GLES3/gl3.h")).read()
calls = re.findall(r"^GL_APICALL\s+(.+?)\s*GL_APIENTRY\s+(gl\w+)\s*\((.*?)\);", text, re.M | re.S)
guest, host = [], []
for n, (ret, name, args) in enumerate(calls):
    ret = ret.strip()
    params = [] if args.strip() == "void" else [re.match(r"(.+?)(\w+)$", a.strip()).groups() for a in args.split(",")]
    pack, unpack = [], []
    for i, (t, p) in enumerate(params):
        t = t.strip()
        if t == "GLfloat":
            pack.append(f"bits({p})"); unpack.append(f"real(a[{i}])")
        elif "*" in t or t == "GLsync":
            pack.append(f"(uint64_t)(uintptr_t){p}"); unpack.append(f"({t})(uintptr_t)a[{i}]")
        else:
            pack.append(f"(uint64_t){p}"); unpack.append(f"({t})a[{i}]")
    call = f"gpu({n}, (const uint64_t[]){{ {', '.join(pack) or '0'} }})"
    body = call + ";" if ret == "void" else f"return ({ret})(uintptr_t){call};" if "*" in ret or ret == "GLsync" else f"return ({ret}){call};"
    guest.append(f"DRIVER {ret} {name}({', '.join(t.strip() + ' ' + p for t, p in params) or 'void'}) {{ {body} }}")
    real = f"{name}({', '.join(unpack)})"
    host.append(f"case {n}: " + (real + "; return 0;" if ret == "void" else f"return (int64_t)(uintptr_t){real};" if "*" in ret or ret == "GLsync" else f"return (int64_t){real};"))
names = ["glBindFramebuffer", "glDrawBuffers", "glReadBuffer", "glInvalidateFramebuffer", "glGetIntegerv"]
order = [c[1] for c in calls]
note = "/* Written by tools/make_gpu.py. */\n"
open(os.path.join(here, "guest/driver/gles_calls.inc"), "w").write(note + "\n".join(guest) + "\n")
open(os.path.join(here, "runtime/harbor_gpu_calls.inc"), "w").write(note + "\n".join(host) + "\n")
open(os.path.join(here, "runtime/harbor_gpu_names.h"), "w").write(note + "enum { " + ", ".join(f"HB_GL_{n} = {order.index(n)}" for n in names) + " };\n")
print(len(calls), "functions")
