#!/usr/bin/env python3
"""Draws the home screen's and the control panel's light in Chrome, from the same shader text as the app: light_preview.py <out.jpg>"""
import asyncio, base64, json, os, re, sys
from playwright.async_api import async_playwright

here = os.path.dirname(os.path.abspath(__file__))
swift = open(os.path.join(here, "../app/Sources/LightShader.swift")).read()
core = re.search(r"//<core>(.*?)//</core>", swift, re.S).group(1)
W, H, S = 393, 852, 2
GLSL = """precision highp float;
uniform vec4 SCREEN,LOOK,MORE,SUN,DEEP,R0,R1,R2,R3; uniform vec3 TOP,MID,LOW; uniform float mode;
#define CTX
#define CTX_
#define RIPPLE(i) (i==0?R0:i==1?R1:i==2?R2:R3)
%s
void over(inout vec3 c,vec4 g){ c=c*(1.-g.w)+g.xyz; }
void main(){ vec2 p=vec2(gl_FragCoord.x,SCREEN.y*SCREEN.z-gl_FragCoord.y)/SCREEN.z; vec3 c=clamp(scene(p/SCREEN.x,LOOK.y),0.,1.); vec4 none=vec4(0.);
  if(mode<.5){
    over(c,pane(p-vec2(196.5,716.),vec2(172.5,56.),34.,p,1.,1.,none,1.,0.));
    vec4 tint[4]; tint[0]=vec4(.36,.47,.58,.72); tint[1]=vec4(.05,.09,.18,.80); tint[2]=vec4(.03,.47,.50,.72); tint[3]=vec4(.93,.44,.24,.74);
    for(int i=0;i<4;i++) over(c,pane(p-vec2(74.+81.7*float(i),704.),vec2(30.),20.,p,.3,1.,tint[i],1.1,0.));
    over(c,pane(p-vec2(105.,310.),vec2(81.,81.),30.,p,1.,1.,none,1.,0.)); over(c,pane(p-vec2(288.,310.),vec2(81.,81.),30.,p,1.,1.,none,1.,0.));
  } else {
    over(c,pane(p-vec2(107.,200.),vec2(82.75),30.,p,1.,1.,none,1.,0.));
    over(c,pane(p-vec2(242.,200.),vec2(37.9,82.75),30.,p,1.,1.,none,1.,0.)); over(c,pane(p-vec2(331.,200.),vec2(37.9,82.75),30.,p,1.,1.,none,1.,0.));
    over(c,pane(p-vec2(107.,335.),vec2(82.75,37.9),30.,p,1.,1.,none,1.,0.)); over(c,pane(p-vec2(286.,335.),vec2(82.75,37.9),30.,p,1.,1.,none,1.,0.));
    for(int i=0;i<4;i++) over(c,pane(p-vec2(61.9+89.75*float(i),425.),vec2(37.9),37.9,p,1.,1.,i==1?vec4(SUN.xyz,.86):none,1.,0.));
  }
  gl_FragColor=vec4(c,1.); }""" % core
#          top                 mid                low                sun              height  deep              size  dark
KINDS = {"dawn":   ((.100,.180,.370), (.400,.480,.680), (.985,.700,.540), (1.0,.86,.66), .085, (.040,.095,.200), .050, 1),
         "midday": ((.130,.440,.680), (.420,.710,.850), (.860,.940,.950), (1.0,.98,.90), .400, (.020,.240,.350), .042, 0),
         "dusk":   ((.120,.075,.250), (.470,.180,.400), (.990,.470,.310), (1.0,.74,.46), .052, (.060,.030,.125), .064, 1),
         "night":  ((.008,.020,.060), (.028,.066,.150), (.105,.185,.320), (.90,.94,1.0), .330, (.004,.012,.038), .034, 1)}
PAGE = """<canvas id=c width=%d height=%d></canvas><script>const gl=c.getContext('webgl',{preserveDrawingBuffer:true});
function sh(k,s){const x=gl.createShader(k);gl.shaderSource(x,s);gl.compileShader(x);if(!gl.getShaderParameter(x,gl.COMPILE_STATUS))throw gl.getShaderInfoLog(x);return x}
const P=gl.createProgram();gl.attachShader(P,sh(gl.VERTEX_SHADER,'attribute vec2 a;void main(){gl_Position=vec4(a,0,1);}'));gl.attachShader(P,sh(gl.FRAGMENT_SHADER,%s));gl.linkProgram(P);gl.useProgram(P);
gl.bindBuffer(gl.ARRAY_BUFFER,gl.createBuffer());gl.bufferData(gl.ARRAY_BUFFER,new Float32Array([-1,-1,3,-1,-1,3]),gl.STATIC_DRAW);gl.enableVertexAttribArray(0);gl.vertexAttribPointer(0,2,gl.FLOAT,false,0,0);
window.shot=o=>{for(const k in o){const l=gl.getUniformLocation(P,k),v=o[k];gl['uniform'+v.length+'f'](l,...v)}gl.drawArrays(gl.TRIANGLES,0,3);return c.toDataURL('image/jpeg',.92)}</script>""" % (W*S, H*S, json.dumps(GLSL))

async def shots(jobs):
    out = []
    async with async_playwright() as p:
        b = await p.chromium.launch(executable_path="/usr/bin/google-chrome", args=["--use-gl=angle", "--use-angle=swiftshader", "--enable-unsafe-swiftshader", "--no-sandbox"])
        page = await b.new_page()
        page.on("pageerror", lambda e: print(e))
        await page.set_content(PAGE)
        for kind, mode, ripple in jobs:
            top, mid, low, sun, height, deep, size, dark = KINDS[kind]
            o = dict(SCREEN=[W, H, S, 12.0], LOOK=[0, mode, 1, 1], MORE=[1, 0.08 * mode, dark, 0], TOP=top, MID=mid, LOW=low, SUN=[*sun, height], DEEP=[*deep, size],
                     R0=[.72, 1.79, 11.2, 1] if ripple else [0] * 4, R1=[0] * 4, R2=[0] * 4, R3=[0] * 4, mode=[mode])
            out.append(base64.b64decode((await page.evaluate("o=>shot(o)", o)).split(",")[1]))
        await b.close()
    return out

if __name__ == "__main__":
    import cv2, numpy as np
    pictures = asyncio.run(shots([(k, m, m == 0 and k == "dusk") for m in (0, 1) for k in KINDS]))
    small = [cv2.resize(cv2.imdecode(np.frombuffer(p, np.uint8), 1), (W, H), interpolation=cv2.INTER_AREA) for p in pictures]
    cv2.imwrite(sys.argv[1], np.vstack([np.hstack(small[:4]), np.hstack(small[4:])]), [cv2.IMWRITE_JPEG_QUALITY, 88])
