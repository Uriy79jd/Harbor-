#!/usr/bin/env python3
"""names.py gl.xml > names.h : every function of OpenGL ES 2 to 3.2 and the additions that the system or Apple's library know, with what the
kernel must know to pass a call on: which of its arguments lie on the stack, and how wide each one is. From Khronos' own list."""
import sys
import xml.etree.ElementTree as ET

MORE = """glEGLImageTargetTexture2DOES glEGLImageTargetRenderbufferStorageOES glBindVertexArrayOES glDeleteVertexArraysOES glGenVertexArraysOES
glIsVertexArrayOES glMapBufferOES glUnmapBufferOES glGetBufferPointervOES glDiscardFramebufferEXT glMapBufferRangeEXT glFlushMappedBufferRangeEXT
glInsertEventMarkerEXT glPushGroupMarkerEXT glPopGroupMarkerEXT glLabelObjectEXT glGetObjectLabelEXT glGenQueriesEXT glDeleteQueriesEXT glIsQueryEXT
glBeginQueryEXT glEndQueryEXT glGetQueryivEXT glGetQueryObjectuivEXT glTexStorage2DEXT glTexStorage3DEXT glDrawArraysInstancedEXT
glDrawElementsInstancedEXT glVertexAttribDivisorEXT""".split()

root = ET.parse(sys.argv[1]).getroot()
names = {}
for feature in root.iter("feature"):
    if feature.get("api") == "gles2":
        for c in feature.iter("command"):
            names[c.get("name")] = None
for n in MORE:
    names[n] = None
for c in root.find("commands"):
    n = c.find("proto/name").text
    if n not in names:
        continue
    kinds, whole, real = "", 0, 0
    for p in c.findall("param"):
        t = "".join(p.itertext())
        t = t[:t.rindex(p.find("name").text)]
        kind = "p" if "*" in t else "f" if "GLfloat" in t or "GLclampf" in t else "l" if any(w in t for w in ("GLintptr", "GLsizeiptr", "GLsync", "GLeglImage", "GLint64", "GLuint64", "GLDEBUGPROC")) else "i"
        if kind == "f":
            real += 1
            assert real <= 8, n
        else:
            whole += 1
            if whole > 8:
                kinds += "4" if kind == "i" else "8"
    names[n] = kinds
print("/* Made by names.py. GL(name, what lies on the stack: 4 or 8 bytes each) */")
for n, k in names.items():
    print(f'GL({n}, "{k}")')
