/* Harbor's light: a sun over water, and glass that is lit by that same sun. OpenGL ES text; tools/light_preview.py draws it in a browser. */
R"(
float hash(vec2 p){ p=fract(p*vec2(123.34,456.21)); p+=dot(p,p+45.32); return fract(p.x*p.y); }
float noise(vec2 p){ vec2 i=floor(p),f=fract(p); f=f*f*(3.-2.*f);
  return mix(mix(hash(i),hash(i+vec2(1.,0.)),f.x),mix(hash(i+vec2(0.,1.)),hash(i+vec2(1.,1.)),f.x),f.y); }
vec2 sunPlace(CTX float ratio){ return vec2(.66+LOOK.x*.12,ratio*(.615-SUN.w+MORE.w)); }
vec3 air(CTX float y){ vec3 c=mix(TOP,MID,smoothstep(0.,.74,y)); return mix(c,LOW,pow(smoothstep(.40,1.,y),1.6)); }
// p: in screen widths. soft: 0 as it is, 1 as seen through frosted glass.
vec3 scene(CTX vec2 p,float soft){
  float ratio=SCREEN.y/SCREEN.x,t=SCREEN.w,h=ratio*.615; vec2 sun=sunPlace(CTX_ ratio); float shine=0.;
  vec2 middle=vec2(.5,h); p=(p-middle)/LOOK.z+middle;
  for(int i=0;i<4;i++){ vec4 r=RIPPLE(i); float age=t-r.z;
    if(r.w>0.&&age>0.&&age<2.6&&p.y>h){ float flat_=2.6; vec2 v=(p-r.xy)*vec2(1.,flat_); float d=length(v)+1e-4,x=d-age*.42;
      float band=exp(-x*x*90.)*exp(-age*1.9)*r.w*smoothstep(0.,.05,p.y-h); p.y-=v.y/d*sin(x*46.)*.010*band; shine+=band*max(cos(x*46.),0.)*.55; } }
  float y=clamp(p.y/h,0.,1.),d=distance(p,sun);
  vec3 sky=air(CTX_ y);
  float cloud=noise(vec2(p.x*1.5+t*.008,p.y*12.))*.6+noise(vec2(p.x*3.4-t*.005+7.,p.y*29.))*.4;
  sky+=(cloud-.5)*mix(.20,.04,soft)*smoothstep(.30,.92,y)*(LOW-TOP*.6+.06);
  float glow=.20*exp(-d*7.)+.17*exp(-d*2.5); sky+=(1.-clamp(sky,0.,1.)*.62)*SUN.xyz*glow*1.7;
  vec3 disc=mix(SUN.xyz,vec3(1.),.45);
  sky=mix(sky,max(sky,disc),(1.-smoothstep(DEEP.w*(1.-.9*soft)-.0025,DEEP.w*(1.+1.7*soft)+.0025,d))*mix(1.,.62,soft));
  // The water: rows of waves that shrink towards the horizon, each tilting the sky it mirrors.
  float down=max(p.y-h,0.),z=1./(down+.022),far=smoothstep(9.,40.,z);
  vec2 w=vec2((p.x-.5)*z,z);
  float a=noise(vec2(w.x*1.5+t*.10,w.y*5.2+t*.42))-.5,b=noise(vec2(w.x*3.9-t*.16,w.y*13.+t*.75))-.5,c=noise(vec2(w.x*8.+t*.2,w.y*27.+t*1.1))-.5;
  float wave=(a*.62+b*.40+c*.22*(1.-far))*(1.-soft*.85)*(1.-far*.55);
  float up=clamp(1.-down/h*1.15-wave*(.16+down*.55),0.,1.);
  vec3 sea=mix(air(CTX_ up)*.88,DEEP.xyz,clamp(.10+down*1.02+wave*.95,0.,1.));
  float side=abs(p.x-sun.x+wave*(.03+down*.30)),width=.022+down*.16+soft*.05;
  float glint=mix(smoothstep(.02,.30,wave+.10),.42,max(soft,far*.8));
  float lit=smoothstep(.30,-.02,MORE.w); 
  sea+=SUN.xyz*exp(-side*side/(width*width))*glint*(.95-.62*smoothstep(0.,.95,down))*lit;
  vec3 k=mix(sky,sea,smoothstep(-.0014-soft*.045,.0014+soft*.045,p.y-h));
  k+=SUN.xyz*.12*exp(-abs(p.y-h)*24.)*exp(-abs(p.x-sun.x)*2.4)*lit;
  k+=mix(SUN.xyz,vec3(1.),.4)*shine*.34;
  return k*(1.-MORE.y);
}
// How far outside a rounded box; its corners are the smooth kind.
float box(vec2 p,vec2 b,float r){ r=min(r,min(b.x,b.y)); vec2 q=abs(p)-b+r,m=max(q,0.);
  float n=r>min(b.x,b.y)-.5?2.:2.5; return min(max(q.x,q.y),0.)+pow(pow(m.x,n)+pow(m.y,n)+1e-6,1./n)-r; }
// A pane of glass. local: from its middle; at: the same place on the screen; both in points. Returns colour already multiplied by opacity.
vec4 pane(CTX vec2 local,vec2 b,float r,vec2 at,float frost,float opacity,vec4 tint,float strength,float glow){
  float d=box(local,b,r); if(d>1.) return vec4(0.);
  vec2 e=vec2(.75,0.); strength*=MORE.x; float dark=MORE.z,small=min(b.x,b.y);
  vec2 n=vec2(box(local+e.xy,b,r)-box(local-e.xy,b,r),box(local+e.yx,b,r)-box(local-e.yx,b,r)); n=n/(length(n)+1e-4);
  float edge=1.-clamp(-d/min(22.,small*.62),0.,1.); edge*=edge; float lens=1.-smoothstep(0.,1.,length(local/b));
  float wide=SCREEN.x,soft=max(frost,LOOK.y);
  vec2 q=at-n*edge*24.*strength-local*lens*.05*strength,s=n*edge*2.5*strength;
  vec3 c=edge*strength>.01?vec3(scene(CTX_ (q-s)/wide,soft).x,scene(CTX_ q/wide,soft).y,scene(CTX_ (q+s)/wide,soft).z):scene(CTX_ q/wide,soft);
  c=mix(c,mix(vec3(1.),TOP*.80+LOW*.04,dark),mix(.34,.46,dark)*frost); c+=vec3(.045)*frost*dark*(1.-local.y/b.y*.5);
  c=mix(c,tint.xyz*(1.12-.30*(local.y/b.y*.5+.5)),tint.w);
  vec2 sun=sunPlace(CTX_ SCREEN.y/SCREEN.x)*wide,toSun=normalize(sun-at+vec2(.01,-30.)); float face=dot(n,toSun);
  float rim=smoothstep(-2.1,-.8,d)*(1.-smoothstep(-.7,.4,d)); vec3 light=mix(SUN.xyz,vec3(1.),.45);
  float in_=max(-d,0.),solid=1.-tint.w*.75;                                   // light fades into the glass from the edge that faces the sun; there is no outline
  c+=light*rim*(.045+.34*pow(max(face,0.),3.)+.10*pow(max(-face,0.),4.))*strength*solid;
  c+=light*(exp(-in_/3.2)*.20+exp(-in_/12.)*.12)*pow(max(face,0.),2.)*strength*solid;
  c+=SUN.xyz*.07*strength*solid*exp(-distance(at,sun)/260.);
  c+=light*glow*(.10+.34*exp(-dot(local/b,local/b)*1.6));
  float o=(1.-smoothstep(-.5,.5,d))*opacity; return vec4(clamp(c,0.,1.)*o,o);
}

)"
