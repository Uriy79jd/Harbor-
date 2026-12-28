/* Harbor's light: a sun over water, and glass that is lit by that same sun. OpenGL ES text; tools/light_preview.py draws it in a browser. */
R"(
float hash(vec2 p){ p=fract(p*vec2(123.34,456.21)); p+=dot(p,p+45.32); return fract(p.x*p.y); }
float noise(vec2 p){ vec2 i=floor(p),f=fract(p); f=f*f*(3.-2.*f);
  return mix(mix(hash(i),hash(i+vec2(1.,0.)),f.x),mix(hash(i+vec2(0.,1.)),hash(i+vec2(1.,1.)),f.x),f.y); }
vec2 sunPlace(CTX float ratio){ return vec2(.66+LOOK.x*.12,ratio*(.615-SUN.w+MORE.w)); }
vec3 air(CTX float y){ vec3 c=mix(TOP,MID,smoothstep(0.,.74,y)); return mix(c,LOW,pow(smoothstep(.40,1.,y),1.6)); }
// Sheets of light, one behind the other, each lit along the edge it is folded at. They drift very slowly.
vec3 silk(CTX vec2 p,float soft){
  float ratio=SCREEN.y/SCREEN.x,t=SCREEN.w*.05,h=ratio*.615; float y=p.y/ratio,lean=LOOK.x*.05;
  vec3 deep=mix(TOP,DEEP.xyz,.45),bright=mix(LOW,SUN.xyz,.30);
  vec3 c=mix(TOP,mix(TOP,MID,.85),smoothstep(-.05,.55,y+.18*(p.x-.5)));
  c+=bright*.20*exp(-dot((p-vec2(.86+lean,ratio*.16))*vec2(1.,.8),(p-vec2(.86+lean,ratio*.16))*vec2(1.,.8))*3.2);
  for(int i=0;i<5;i++){ float k=float(i),q=p.x+lean*(k+1.)*.6;
    float edge=.30+k*.135-WALL.w*(2.2-k)*.075+(.150-.012*k+WALL.w*.05)*sin(WALL.w*.9+q*(1.75+.23*k)+k*1.9+t*(1.+.2*k)+.6)+.045*sin(q*4.1-k*2.3-t*1.4)-(.20-.07*k)*(q-.5);
    float d=(y-edge)*ratio,slope=.5+.5*sin(q*(1.75+.23*k)+k*1.9+t*(1.+.2*k)+2.1);
    float cover=smoothstep(-.0016-soft*.085,.0016+soft*.085,d),in_=max(d,0.);
    vec3 body=mix(mix(MID,LOW,.18+.62*slope),deep,clamp(.10+k*.13+in_*(1.25-.12*k),0.,1.));
    float fold=exp(-in_/(.016+soft*.07))*.42+exp(-in_/.13)*.40; body+=bright*fold*(.20+.80*slope)*(.92-.13*k);
    c*=1.-.34*exp(-max(-d,0.)/.075)*(1.-cover);                      // the shadow it throws on the one behind
    c=mix(c,body,cover*.965); }
  return c;
}
// Large discs of thin coloured glass that float over each other.
vec3 discs(CTX vec2 p,float soft){
  float ratio=SCREEN.y/SCREEN.x,t=SCREEN.w*.09; vec3 c=mix(TOP,MID,smoothstep(0.,ratio,p.y+.3*(p.x-.5)));
  for(int i=0;i<5;i++){ float k=float(i),r=.58-.055*k+WALL.w*.07;
    vec2 m=vec2(.5+.42*sin(k*2.4+t*(.7+.1*k)+WALL.w*.8),ratio*(.16+.19*k)+.07*cos(k*1.7+t)); m.x+=LOOK.x*.05*(k+1.)*.6;
    vec2 v=p-m; float d=length(v)-r,cover=smoothstep(.0016+soft*.10,-.0016-soft*.10,d),in_=max(-d,0.),up=.5-.5*v.y/r;
    vec3 body=mix(mix(MID,LOW,fract(k*.41+.15)),SUN.xyz,.22*up); body=mix(body,DEEP.xyz,.34*(1.-up));
    c*=1.-.26*exp(-max(d,0.)/.10)*(1.-cover); c=mix(c,body,cover*(.62+.18*up));
    c+=mix(LOW,SUN.xyz,.5)*cover*(exp(-in_/(.010+soft*.06))*.45+exp(-in_/.10)*.22)*pow(clamp(.5-.5*dot(v/(length(v)+1e-4),normalize(vec2(.5,.9))),0.,1.),1.6); }
  return c;
}
vec3 wallpaper(CTX vec2 p,float soft){
  float ratio=SCREEN.y/SCREEN.x; vec2 middle=vec2(.5,ratio*.5); p=(p-middle)/(LOOK.z+WALL.w*.04)+middle; vec3 c;
  if(WALL.z<1.){ if(WALL.y<=0.) c=silk(CTX_ p,soft); else if(WALL.y>=1.) c=discs(CTX_ p,soft); else c=mix(silk(CTX_ p,soft),discs(CTX_ p,soft),WALL.y); }
  if(WALL.z>0.){ vec2 size=vec2(textureSize(PHOTO,0)); float a=size.x/size.y*ratio; vec2 q=vec2(p.x,p.y/ratio)-.5; q.x+=LOOK.x*.012; q*=.95; if(a>1.) q.x/=a; else q.y*=a;
    vec3 f=textureLod(PHOTO,q+.5,max(log2(size.y/900.),0.)+soft*4.6).rgb; if(soft>.35){ vec2 e=vec2(.03,.02)*soft; f=(f+textureLod(PHOTO,q+.5+e,soft*4.6).rgb+textureLod(PHOTO,q+.5-e,soft*4.6).rgb)/3.; } c=WALL.z<1.?mix(c,f,WALL.z):f; }
  return c*(1.-MORE.y);
}
// p: in screen widths. soft: 0 as it is, 1 as seen through frosted glass.
vec3 scene(CTX vec2 p,float soft){
  if(WALL.x<.5) return wallpaper(CTX_ p,soft);
  float ratio=SCREEN.y/SCREEN.x,t=SCREEN.w,h=ratio*.615; vec2 sun=sunPlace(CTX_ ratio); float shine=0.;
  vec2 middle=vec2(.5,h); p=(p-middle)/LOOK.z+middle;
  for(int i=0;i<4;i++){ vec4 r=RIPPLE(i); float age=t-r.z;
    if(r.w>0.&&age>0.&&age<2.6&&p.y>h){ float flat_=2.6; vec2 v=(p-r.xy)*vec2(1.,flat_); float d=length(v)+1e-4,x=d-age*.42;
      float band=exp(-x*x*90.)*exp(-age*1.9)*r.w*smoothstep(0.,.05,p.y-h); p.y-=v.y/d*sin(x*46.)*.010*band; shine+=band*max(cos(x*46.),0.)*.26; } }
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
// What a thick piece of glass with a rounded edge does to the light, worked out from its shape: d is how far inside its outline we are (below 0).
// Returns how far away the light comes from that is seen here (in points), and how steep the glass is.
vec2 lens(float d,float wide,float thick){
  float t=clamp(-d/wide,0.,1.),u=1.-t,k=max(1.-u*u*u*u,1e-4),height=sqrt(sqrt(k)),slope=min(u*u*u/(height*height*height)*thick/wide,9.);
  float in_=atan(slope),out_=asin(sin(in_)/1.48); return vec2(tan(in_-out_)*(height*thick+thick*.55),slope);
}
// The light on the glass itself: a bright edge towards the key light, a softer one across from it, and none between them.
vec3 shining(CTX vec3 c,float d,vec2 n,vec2 at,vec2 sun,float amount,float solid){
  vec2 key=normalize(mix(vec2(-.45,-.9),normalize(sun-at+vec2(.01,-20.)),.45)+vec2(LOOK.x*.5,0.)); float a=dot(n,key),in_=max(-d,0.);
  vec3 light=mix(SUN.xyz,vec3(1.),.62); float line=smoothstep(-1.9,-1.,d)*(1.-smoothstep(-.6,.4,d));
  float front=pow(max(a,0.),1.6),rear=pow(max(-a,0.),2.4);
  c*=1.-(exp(-in_/4.)*.20*max(-a,0.)+exp(-in_/2.2)*.10)*amount*solid;
  c+=light*line*(.05+.50*front+.24*rear)*amount*solid;
  c+=light*(exp(-in_/2.6)*.13*front+exp(-in_/9.)*.06*front+exp(-in_/7.)*.05*rear)*amount*solid;
  return c;
}
float shadow(vec2 local,vec2 b,float r){ float d=box(local-vec2(0.,min(b.y*.12,7.)),b,r); return exp(-max(d,0.)/11.)*.26; }
// A pane of glass over the scene. local: from its middle; at: the same place on the screen; both in points. Returns colour already multiplied by opacity.
vec4 pane(CTX vec2 local,vec2 b,float r,vec2 at,float frost,float opacity,vec4 tint,float strength,float glow){
  float d=box(local,b,r),under=shadow(local,b,r)*min(strength,1.)*mix(.55,1.,MORE.z); if(d>1.) return vec4(0.,0.,0.,under*opacity*(1.-smoothstep(22.,30.,d)));
  vec2 e=vec2(.75,0.); strength*=MORE.x; float dark=MORE.z,small=min(b.x,b.y),wide=SCREEN.x,solid=1.-tint.w*.72;
  vec2 n=vec2(box(local+e.xy,b,r)-box(local-e.xy,b,r),box(local+e.yx,b,r)-box(local-e.yx,b,r)); n=n/(length(n)+1e-4);
  vec2 g=lens(d,min(small*.92,30.),min(small*.80,34.))*strength; float depth=clamp(-d/24.,0.,1.),soft=max(frost*mix(.30,1.,depth),LOOK.y);
  vec2 q=at-n*g.x-local*.045*strength,s=n*g.x*.075;
  vec3 c=tint.w>.985?vec3(0.):g.x>.4?vec3(scene(CTX_ (q-s)/wide,soft).x,scene(CTX_ q/wide,soft).y,scene(CTX_ (q+s)/wide,soft).z):scene(CTX_ q/wide,soft);
  float grey=dot(c,vec3(.3,.59,.11)); c=mix(vec3(grey),c,1.22);                               // glass gathers colour
  c=mix(c,mix(vec3(1.),TOP*.70,dark),mix(.40,.26,dark)*frost)+vec3(.050)*frost*dark*(1.-local.y/b.y*.6);
  c=mix(c,tint.xyz*(1.14-.34*(local.y/b.y*.5+.5)),tint.w);
  vec2 sun=sunPlace(CTX_ SCREEN.y/SCREEN.x)*wide; c=shining(CTX_ c,d,n,at,sun,strength,solid);
  c+=SUN.xyz*.03*strength*solid*exp(-distance(at,sun)/240.);
  c+=mix(SUN.xyz,vec3(1.),.45)*glow*(.04+.13*exp(-dot(local/b,local/b)*1.6));
  float a=(1.-smoothstep(-.5,.5,d)); return vec4(clamp(c,0.,1.)*a*opacity,mix(under,1.,a)*opacity);
}
)"
