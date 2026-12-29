#!/usr/bin/env python3
"""glass.py SYSTEM: gives OpenHarmony's glass its look.

What OpenHarmony calls frosted glass gets everything it needs: the picture of what lies behind, blurred, and for each point the distance to the edge
and the direction of it. But the public release only lays a tint over the picture; the look itself is in a library of Huawei's that is not part of
OpenHarmony (libgraphics_effect_ext). So the text of its shader is replaced here by one that bends the picture at the edge as thick glass does, makes
its colors stronger and lets light catch the rim. The program holds the length of the text, so the new one is filled up with spaces.

materialColor is the tint of the glass; with no tint (alpha 0) its color has no use of its own."""
import re, sys

LOOK = '''
uniform shader image;
uniform shader sdfNormalImg;
uniform vec4 materialColor;
vec4 main(vec2 p)
{
vec4 n = sdfNormalImg.eval(p);
float d = -n.a, e = 1.0 - clamp(d / 26.0, 0.0, 1.0);
vec2 g = n.xy, o = g * e * e * 34.0;
vec4 c = image.eval(p - o);
c.r = image.eval(p - o * 1.2).r;
c.b = image.eval(p - o * 0.8).b;
float l = dot(c.rgb, vec3(0.3, 0.6, 0.1));
vec3 v = mix(vec3(l), c.rgb, 1.3) * 0.86 + 0.12;
float r = smoothstep(3.0, 0.5, d) * (0.15 + 0.6 * abs(dot(g, vec2(0.5, 0.86))));
v = mix(v, materialColor.rgb, materialColor.a) + r;
return vec4(min(v, 1.0), 1.0) * clamp(d, 0.0, 1.0);
}
'''


def main(system):
    path = system + '/system/lib64/libgraphics_effect.z.so'
    data = open(path, 'rb').read()
    old = [m for m in re.finditer(rb'[^\0]*\bsdfNormalImg\b[^\0]*', data) if b'Frosted glass shader: composites' in m.group()]
    if len(old) != 1:
        sys.exit(f'{path}: the shader of the frosted glass is there {len(old)} times')
    new = LOOK.encode()
    room = len(old[0].group())
    if len(new) > room:
        sys.exit(f'the new shader has {len(new)} characters, there is room for {room}')
    open(path, 'wb').write(data[:old[0].start()] + new.ljust(room) + data[old[0].end():])
    print(f'the glass has its look ({len(new)} of {room} characters)')


if __name__ == '__main__':
    main(sys.argv[1])
