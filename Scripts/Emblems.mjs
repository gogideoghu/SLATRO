// SLATRO · Enamel / 64. Original pixel designs, rendered without third-party assets.
// Run from the project root with Node 22+. Only the final exports use the 512 grid.
import {readFileSync,writeFileSync,mkdirSync} from 'node:fs';
import {crc32,deflateSync} from 'node:zlib';
import {join,dirname} from 'node:path';
import assert from 'node:assert/strict';

const colors={
  brass:'713324 bd5721 f28720 ffb32c ffdb56 ffffad fffff4',
  ruby:'531939 922040 c52442 f3394b ff735d ffbe87 ffffe2',
  green:'07354c 075848 0b8d5e 14c771 70ed83 d5ff96 ffffe4',
  blue:'151e53 18328d 1653cd 2484f4 38bdff a5edff f7ffff',
  ice:'123553 146086 199aad 21d6cf 67ffe1 c7fff5 ffffff',
  violet:'301650 552186 8837cb ab5cf4 dc90ff ffc7ff ffffff',
  rose:'601d4c a22661 da3778 fa5885 ff98ad ffd9bf ffffff',
  steel:'19233b 354564 506d91 7e9bb4 aecbd2 e5f9ef fffffa',
  ivory:'543043 9c6255 c58b65 e9b981 ffdfa1 fff5ce ffffff',
  coal:'090f21 141d34 233352 334864 52667d 839caf bce6e9',
  orange:'602037 a93327 e75322 ff7526 ffb740 ffe284 fffff0'
};
const [Y,R,G,B,T,V,H,S,I,D,O]=Object.values(colors).map(s=>s.split(' '));
const K='0b1226',W='fffce3';
const {sin,cos,PI,hypot,min,max,abs,round,floor}=Math;
const rad=a=>PI*a/180;
let ops, mat;
function at(x,y,s,draw,angle=0,mirror=false){
  const old=mat,c=cos(rad(angle)),d=sin(rad(angle));
  mat=(a,b)=>old(x+s*((mirror?-a:a)*c-b*d),y+s*((mirror?-a:a)*d+b*c));
  draw(); mat=old;
}
const face=(x,y,s,draw,angle=0,mirror=false)=>at(x,y,s,()=>at(-32,-32,1,draw),angle,mirror);
function poly(c,coords,rim=2,style='plate'){
  const points=[];
  for(let i=0;i<coords.length;i+=2)points.push(mat(coords[i],coords[i+1]));
  ops.push({c,points,rim,style});
}
function box(c,x,y,w,h,b=2,r=2){
  b=min(w/2,h/2,b);
  poly(c,[x+b,y,x+w-b,y,x+w,y+b,x+w,y+h-b,x+w-b,y+h,x+b,y+h,x,y+h-b,x,y+b],r);
}
const flat=(c,...a)=>poly(c,a,0);
const rect=(c,x,y,w,h)=>box(c,x,y,w,h,0,0);
function oval(c,x,y,w,h=w,r=2,mode='ball'){
  const path=[];
  for(let i=0;i<32;i++)path.push(x+w*cos(i*PI/16),y+h*sin(i*PI/16));
  poly(c,path,r,mode);
}
const dot=(c,x,y,r)=>oval(c,x,y,r,r,0);
function line(c,w,...p){
  for(let i=2;i<p.length;i+=2){
    const [x,y,a,b]=p.slice(i-2,i+2),n=hypot(a-x,b-y)||1,u=(b-y)*w/n/2,v=(x-a)*w/n/2;
    flat(c,x+u,y+v,a+u,b+v,a-u,b-v,x-u,y-v);
    dot(c,x,y,w/2);dot(c,a,b,w/2);
  }
}
function pipe(c,w,...p){line(K,w+4,...p);line(c[1],w,...p);line(c[4],w*.6,...p.map(v=>v-.6));}
function rays(c,x,y,r,t,n=8,a=0,b=2){
  const list=[];
  for(let i=0;i<n*2;i++)list.push(x+(i%2?t:r)*cos(rad(a+180*i/n)),y+(i%2?t:r)*sin(rad(a+180*i/n)));
  poly(c,list,b);
}
const glint=(x,y,r=6,c=W)=>rays(c,x,y,r,r*.32,4,0,0);
const spark=(x,y,r=8,c=Y)=>rays(c,x,y,r,r*.43,4,0,1.5);
const rim=(c,x,y,r,d=2)=>oval(c,x,y,r,r,d,'plate');
function pin(x,y,s=3,c=S){rim(c,x,y,s,1);line(K,1.3,x-s*.4,y+s*.3,x+s*.4,y-s*.3);}
function raster(draw,span=56){
  ops=[];mat=(x,y)=>[x,y];draw();
  function bounds(p){
    const x=p.map(v=>v[0]),y=p.map(v=>v[1]);return [min(...x),min(...y),max(...x),max(...y)];
  }
  const [x0,y0,x1,y1]=bounds(ops.flatMap(o=>o.points)),s=span/max(x1-x0,y1-y0);
  const img=Array(4096).fill(null);
  for(const {c,points,rim,style} of ops){
    const p=points.map(([x,y])=>[32+(x-(x0+x1)/2)*s,31+(y-(y0+y1)/2)*s]);
    const [l,t,r,b]=bounds(p);
    for(let j=max(0,floor(t-3));j<min(64,b+4);j++)for(let i=max(0,floor(l-3));i<min(64,r+3);i++){
      const x=i+.5,y=j+.5;
      let inside=false,dist=1e6,nx,ny;
      for(let k=0,h=p.length-1;k<p.length;h=k++){
        const [a,b]=p[h],[e,f]=p[k],u=e-a,v=f-b;
        if((b>y)!=(f>y)&&x<a+u*(y-b)/v)inside=!inside;
        const q=min(1,max(0,((x-a)*u+(y-b)*v)/(u*u+v*v||1)));
        const dx=x-a-u*q,dy=y-b-v*q,d=dx*dx+dy*dy;
        if(d<dist){dist=d;nx=dx;ny=dy;}
      }
      dist=Math.sqrt(dist);
      if(!inside && (!rim || dist>rim)) continue;
      let shade=K;
      if(inside && typeof c==='string')shade=c;
      else if(inside){
        const ax=(x-l)/(r-l),ay=(y-t)/(b-t);
        let band;
        if(style==='ball'){
          const fall=hypot((ax-.31)*1.08,ay-.24);
          band=fall<.11?6:fall<.2?5:fall<.35?4:fall<.54?3:fall<.68?2:fall<.78?1:0;
          if(dist<1.5&&ay>.66)band=3;
        } else {
          const pos=ay*.72+ax*.28;
          band=pos<.24?4:pos<.57?3:pos<.78?2:1;
          if(ax+ay*.51>.48&&ax+ay*.51<.61)band++;
          if(dist<2.25)band=(ny+.68*nx>0)?(dist<1.1?5:4):(dist<1.1?0:1);
        }
        shade=c[band];
      }
      img[64*j+i]=shade;
    }
  }
  // Lower gasket gives a shared one-pixel cast shadow and seals diagonal joins.
  const result=img.slice();
  for(let i=0;i<4031;i++)if(img[i]&&!img[i+64])result[i+64]=K;
  return result;
}
function u32(v){const n=Buffer.alloc(4);n.writeUInt32BE(v);return n;}
function png(file,pixels,w,scale){
  const n=w*scale, stride=4*n+1,buf=Buffer.alloc(n*stride);
  const chunk=(tag,body)=>{const bytes=Buffer.concat([Buffer.from(tag),body]);return Buffer.concat([u32(body.length),bytes,u32(crc32(bytes))]);};
  for(let y=0;y<w;y++){
    const offset=y*scale*stride;
    for(let x=0;x<w;x++){
      const hex=pixels[y*w+x];if(!hex)continue;
      assert.match(hex,/^[0-9a-f]{6}$/);
      const color=parseInt(hex+'ff',16);
      for(let k=0;k<scale;k++)buf.writeUInt32BE(color,offset+1+4*(x*scale+k));
    }
    for(let k=1;k<scale;k++)buf.copy(buf,offset+k*stride,offset,offset+stride);
  }
  const bytes=Buffer.concat([Buffer.from('89504e470d0a1a0a','hex'),chunk('IHDR',Buffer.concat([u32(n),u32(n),Buffer.from([8,6,0,0,0])])),chunk('IDAT',deflateSync(buf,{level:9})),chunk('IEND',Buffer.alloc(0))]);
  if(file)writeFileSync(file,bytes);
  return bytes;
}
function svg(file,a){
  const runs=new Map();
  for(let y=0;y<64;y++)for(let x=0;x<64;){
    const c=a[y*64+x],start=x++;
    while(x<64&&a[y*64+x]===c)x++;
    if(c)runs.set(c,(runs.get(c)||'')+'M'+start+' '+y+'h'+(x-start)+'v1H'+start+'z');
  }
  writeFileSync(file,'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 64 64" width="512" height="512" shape-rendering="crispEdges">\n'+[...runs].map(([c,p])=>'  <path fill="#'+c+'" d="'+p+'"/>').join('\n')+'\n</svg>\n');
}


function leaf(x,y,s=1,a=0){
  at(x,y,s,()=>{
    poly(G,[-12,6,-10,-3,-4,-9,5,-10,15,-6,9,2,1,6,-5,6],1.6);
    line(G[1],2,-10,5,-1,-2,8,-6);line(G[5],2,-6,-4,-1,-7,4,-7);
  },a);
}
function cherry(){
  pipe(G,3,16,35,21,21,35,7,40,19,45,32);
  leaf(48,12,.93,32);
  oval(R,17,40,14,14);oval(R,44,45,16,15);
  line(R[0],2,14,28,19,30,22,28);line(R[0],2,39,33,44,35,48,33);
  glint(10,36,4);glint(37,41,5);
}
function lemon(){
  poly(Y,[3,41,8,37,11,25,20,17,30,14,45,15,54,12,60,17,57,25,55,39,47,48,34,55,20,56,14,53,6,53,2,49],2.3,'ball');
  poly('ffda31',[9,45,13,32,20,24,29,20,41,20,49,24,45,38,36,44,20,49,12,48],0);
  line('fff9aa',4,14,38,18,30,24,26,31,24);dot(W,34,24,2);
  for(const [x,y] of [[36,46],[41,42],[33,49],[45,45],[47,38],[25,50]])rect(Y[1],x,y,2,2);
  leaf(32,9,1.16,43);line(G[0],2,44,18,50,12);
}
function bell(){
  rim(Y,32,9,7);dot(K,32,9,3);
  oval(O,32,54,8,7);
  poly(Y,[8,47,15,37,17,23,21,16,26,12,38,12,44,16,48,24,50,37,57,47]);
  flat(Y[1],38,15,44,21,45,38,49,44,39,44);
  line(Y[5],4,20,36,23,23,27,19);line(Y[0],2,16,39,48,39);
  box(Y,5,44,54,9,3);rect(W,11,46,15,2);
  glint(22,25,4);rect(Y[3],40,25,2,10);
}
function clover(){
  pipe(G,4,33,31,35,46,42,58,48,58);
  for(let i=0;i<4;i++)at(30,29,1,()=>{
    poly(G,[0,0,-15,-4,-24,-7,-28,-12,-28,-19,-23,-22,-18,-18,-21,-24,-16,-29,-9,-28,-5,-22,-3,-12],1.8,'ball');
    line(G[1],2,-14,-14,-3,-3);
    flat(G[4],-7,-3,-20,-9,-16,-10);
  },i*90);
  rim(Y,30,29,6,1.6);glint(29,28,5);
}
function gem(c=B){
  poly(c,[2,24,15,8,49,8,62,24,32,58],2.4);
  flat(c[5],3,23,15,9,18,23);flat(c[3],15,9,32,9,18,23);
  flat(W,18,23,32,9,45,23);flat(c[5],23,23,33,12,45,23);
  flat(c[2],33,9,49,9,46,23);flat(c[4],46,23,49,9,60,23);
  flat(c[4],4,25,18,25,31,55);flat(c[0],46,25,60,25,32,57);
  flat(c[3],18,25,46,25,32,58);flat(c[4],19,25,32,25,32,55);
  flat(c[1],32,54,45,26,37,26);
  line(c[0],1.5,3,24,61,24);line(c[1],1.5,15,10,18,24,32,56);
  glint(18,22,8);
}
function crown(){
  poly(Y,[4,15,19,26,32,6,45,26,60,15,53,53,11,53],2.3);
  flat(Y[1],8,22,17,29,22,42,12,42);flat(Y[0],55,23,47,30,40,42,52,42);
  box(Y,9,44,46,11,3);rect(W,15,47,20,2);
  poly(R,[32,21,41,32,32,43,23,32],1.7);glint(31,29,4);
  for(const x of [15,49])oval(T,x,36,3,4,1.2);
  for(const [x,y] of [[4,14],[32,6],[60,14]])oval(Y,x,y,4,4,1.6);
}
function seven(){
  poly(Y,[7,8,51,8,59,16,56,23,47,32,39,45,36,59,13,59,18,45,35,27,23,27,19,32,7,32],2.5);
  poly(R,[5,5,52,5,56,14,42,31,35,43,32,55,13,55,19,42,36,22,19,22,16,28,5,28],1.7);
  flat(R[3],9,11,48,11,39,18,12,18);
  line(W,2,9,19,9,10,33,10);line(R[5],2,18,51,23,42,38,24);
  spark(51,12,11,Y);glint(51,12,7);
}
const Symbols={cherry,lemon,bell,clover,diamond:()=>gem(),crown,seven};

// Reusable mechanisms. Centers and distances are expressed in source pixels.
function toothed(x,y,r,c,n=8,a=0){
  const p=[];
  for(let i=0;i<n;i++)for(const [turn,k] of [[-.29,.76],[-.19,1],[.19,1],[.29,.76]]){
    const t=rad(a+(i+turn)*360/n);p.push(x+r*k*cos(t),y+r*k*sin(t));
  }
  poly(c,p);rim(D,x,y,.56*r,1.4);rim(c,x,y,.36*r,1.3);dot(K,x,y,.13*r);
}
function bolt(x=32,y=32,s=1,c=Y,a=0){
  at(x,y,s,()=>{poly(c,[1,-28,20,-28,5,-7,18,-7,-14,29,-6,6,-20,6]);flat(c[5],2,-25,11,-25,-7,-6);},a);
}
function flame(x=32,y=32,s=1,c=R){
  at(x,y,s,()=>{
    poly(c,[-3,-29,8,-21,12,-9,18,-14,22,2,20,14,12,23,0,27,-14,23,-22,14,-23,3,-16,-13,-13,-5,-5,-16]);
    flat(O[3],-14,3,-10,7,-1,-14,4,1,13,-3,14,12,8,20,0,24,-9,20,-16,13);
    flat(Y[5],-6,17,1,2,7,15,4,22,-3,22);
  });
}
function chip(x=32,y=32,r=25,c=B){
  rim(D,x,y+2,r);rim(c,x,y-1,r);
  for(let i=0;i<8;i++)at(x,y-1,r,()=>flat(I[5],-.1,-.94,.1,-.94,.08,-.72,-.08,-.72),i*45);
  rim(I,x,y-1,r*.64,1.6);rim(c,x,y-1,r*.46,0);
}
function coin(x,y,r=15){
  rim(Y,x,y+2,r);rim(Y,x,y-1,r,1.5);rim(O,x,y-1,r*.66,1);
  rays(Y,x,y-1,r*.55,r*.28,4,0,0);
}
function arrow(x,y,s,c,a=0){
  at(x,y,s,()=>poly(c,[-21,-7,0,-7,0,-16,22,0,0,16,0,7,-21,7]),a);
}
function dial(x,y,r,c,a=-55){
  rim(S,x,y,r);rim(D,x,y,r*.8,1);
  for(let i=0;i<9;i++)at(x,y,r,()=>rect(i>5?R[4]:T[4],-.045,-.71,.09,.17),-120+30*i);
  at(x,y,1,()=>poly(c,[-5,-4,r*.7,0,-5,4],1),a);pin(x,y,3);
}
function motor(x,y,s,c,a=0){
  at(x,y,s,()=>{
    box(S,-29,-6,58,12);box(c,-21,-15,40,30,5);
    for(let i of [-21,14])box(S,i,-17,8,34,2,1.5);
    for(let i of [-7,0,7])rect(c[0],-9,i-1,19,3);
  },a);
}
function storage(c=Y){
  box(D,6,19,52,37,4);box(c,6,11,52,22,7);
  box(c,8,33,48,20,3,1);for(let x of [13,45])box(S,x,12,6,41,1,1);
  box(Y,24,26,16,16);dot(K,32,33,3);rect(K,31,34,3,5);
}
function jester(){
  poly(V,[8,33,3,11,11,9,25,16,30,5,41,4,41,18,54,13,61,16,55,37]);
  flat(H[3],6,13,18,16,25,30,10,30);flat(T[3],45,23,56,17,54,33,40,32);
  for(let [x,y] of [[5,11],[36,5],[59,15]])oval(Y,x,y,5);
  poly(I,[11,28,27,31,32,35,39,30,54,28,52,44,43,54,32,60,19,53,12,44]);
  flat(K,15,32,27,37,24,42,18,40);flat(K,49,32,37,37,40,42,46,40);
  line(K,2.8,21,45,30,50,36,50,45,44);oval(R,32,40,5,5,1.4);
}
function schematic(){
  box(B,6,7,50,51,4);
  for(let i=16;i<55;i+=9){rect(B[2],i,10,1,44);rect(B[2],10,i,42,1);}
  box(T,4,5,54,8);box(T,4,51,54,8);
  line(W,2,14,21,14,39,31,39,31,20,20,20);
  arrow(38,31,.79,I);
}
function tank(c=G){
  box(S,19,3,26,10);box(c,11,12,42,47,6);
  box(D,16,19,32,33,2,1);for(let i=0;i<3;i++)box(c,20,23+9*i,24,6,1,0);
}
function heatAmp(){
  poly(R,[1,30,22,6,42,6,63,30,48,30,48,47,16,47,16,30]);
  rim(D,32,38,21);flame(32,37,.72,O);glint(30,44,4);
}
function transformer(){
  box(B,7,12,50,41,5);
  for(const i of [9,18,27,36,45])box(S,i,6,8,54,3,1.5);
  chip(38,39,18,T);bolt(25,25,.85);
}
function royalGear(){toothed(32,37,26,S);face(32,19,.82,crown);}
const Jokers={classic:jester,blueprint:schematic,heat_amp:heatAmp,power_chip:transformer,gear_master:royalGear};


function coil(x,y,s,c=O,a=0){
  at(x,y,s,()=>{
    box(S,-30,-8,60,16);for(let i=-20;i<21;i+=10)box(c,i-5,-16,10,32,4,1.6);
    for(let i of [-26,26])box(S,i-3,-20,6,40,2,1);
  },a);
}
function battery(x,y,s,c,a=0){
  at(x,y,s,()=>{
    box(S,22,-8,9,16);box(c,-28,-16,51,32,6);
    box(S,-28,-15,8,30);box(D,-16,-11,34,22);
    for(let i of [-12,-2,8])box(c,i,-7,6,14,0,0);
  },a);
}
function cpu(c=B){
  for(let i of [16,26,36,46]){
    box(Y,i-2,3,5,58,1,1.5);box(Y,3,i-2,58,5,1,1.5);
  }
  box(S,9,9,46,46,5);box(c,14,14,36,36,5);
}
function reel(x,y,s,c=I,a=0){
  at(x,y,s,()=>{
    box(c,-14,-23,28,46,6);
    box(D,-14,-13,28,26,0,1.5);box(c,-12,-10,24,20,0,0);
    rect(c[1],-10,-19,20,3);rect(c[0],-9,15,18,3);
  },a);
}
function star(x=32,y=32,s=1,c=Y){rays(c,x,y,27*s,13*s,5,-90);}
function cross(x,y,s,c=G,a=0){
  at(x,y,s,()=>poly(c,[-6,-18,6,-18,6,-6,18,-6,18,6,6,6,6,18,-6,18,-6,6,-18,6,-18,-6,-6,-6]),a);
}
function links(x,y,s,c=Y,a=0){
  at(x,y,s,()=>{
    for(let i of [-12,12]){
      box(i<0?S:c,i-16,-12,32,24,8);box(D,i-10,-5,20,10,4,1.2);
    }
    box(I,-12,-3,24,6,2,1.3);
  },a);
}
function tube(c,x,y,s=1,a=0){
  at(x,y,s,()=>{
    box(S,-11,-27,22,54,4);box(D,-14,-20,28,40,8);box(c,-10,-16,20,32,5,1);
    rect(W,-8,-11,3,15);rect(c[0],-6,8,12,3);
  },a);
}
function wings(c=Y){
  for(const m of [false,true])at(32,32,1,()=>{
    poly(c,[0,0,16,-15,33,-18,28,-6,24,-6,24,0,12,10,1,12]);
    line(c[1],2,14,-1,25,-8);
  },0,m);
}
function fan(c=T,n=5){
  for(let i=0;i<n;i++)at(32,32,1,()=>poly(c,[0,1,-6,-12,-6,-23,3,-29,14,-24,9,-19,5,-3]),360*i/n);
  rim(S,32,32,10);pin(32,32,5,c);
}
function chain(x,y,r,c){
  rim(c,x,y,r);rim(D,x,y,r*.68,1.3);
  for(let i=0;i<6;i++)at(x,y,1,()=>dot(W,0,-r*.84,1.45),60*i);
}
function money(x,y,s=1){
  at(x,y,s,()=>{
    line(K,3,0,-13,0,13);
    line(K,3.6,6,-8,-4,-8,-7,-5,-5,-2,5,2,7,5,4,8,-7,8);
  });
}
function rotor(c=T){
  chain(32,32,27,S);rays(c,32,32,18,10,6,0,1);oval(c,32,32,8);
}
function eye(c=T){
  poly(S,[1,32,16,15,32,10,48,15,63,32,48,49,32,54,16,49]);
  rim(D,32,32,20);oval(c,32,32,15,15,1.5);dot(K,32,32,7);glint(27,26,6);
}
function flask(c=T){
  poly(S,[23,9,41,9,41,22,58,49,55,56,9,56,6,49,23,22]);
  box(I,19,4,26,8);poly(c,[22,32,42,32,52,51,12,51],1.3);dot(W,25,40,3);dot(W,34,45,2);rect(W,27,15,4,12);
}
function glove(c=Y){
  for(let [x,y] of [[13,15],[23,8],[33,4],[43,10]])box(c,x,y,9,32,4,1.6);
  poly(c,[12,29,51,29,56,22,61,24,60,33,49,47,45,56,19,56,13,44]);
  box(S,16,49,32,11);pin(23,54,2);line(c[0],2,30,41,38,34,47,33);
}
function moneyBag(){
  poly(Y,[19,4,32,9,46,4,40,19,54,34,58,49,50,57,14,57,6,49,10,34,24,19]);
  box(R,19,15,26,7);money(32,39,1);
}
function press(c=Y){
  box(D,6,7,52,52);box(S,12,11,40,42);box(D,19,17,26,30);
  box(c,3,4,58,12);box(c,3,48,58,12);box(S,22,15,20,11);
  for(let x of [10,54])for(let y of [10,54])pin(x,y,2.7);
}
function bomb(){
  pipe(Y,4,32,24,34,7,42,4,52,10);box(S,23,12,21,12);
  oval(D,31,38,23);line(S[4],3,13,35,18,27,23,25);spark(53,10);
}
function pair(c,s=1){
  face(32,32,s,()=>{reel(17,32,1,c);reel(47,32,1,c);for(let x of [17,47])spark(x,32,9);});
}
function wingsBadge(draw,c=Y){wings(c);face(32,35,.72,draw);}
function wave(y,c=T){
  const p=[6,y,17,y,23,y-12,31,y+11,39,y-9,45,y,59,y];
  pipe(c,4,...p);
}
function sword(x,y,s,c=S,a=40){
  at(x,y,s,()=>{
    box(O,-4,11,8,20);poly(c,[0,-32,7,-20,7,12,-7,12,-7,-20]);rect(c[5],-4,-19,4,26);
    box(Y,-15,8,30,7);pin(0,12,4,R);
  },a);
}


function shield(c){
  poly(c,[32,4,59,13,56,35,46,50,32,60,17,50,8,35,5,13]);
  poly(D,[32,11,51,18,48,36,32,53,16,36,13,18],1);
}
function prism(){
  poly(B,[30,5,58,54,5,54],2.5);flat(B[5],30,10,28,45,11,50);flat(B[1],33,15,49,49,33,44);
}
function page(c){
  poly(c,[11,4,41,4,54,17,54,60,11,60]);
  poly(S,[41,5,41,17,53,17],1);
  for(const y of [23,31,39,47])rect(c[1],18,y,26,3);
}
function bars(c=Y){
  for(let i=0;i<3;i++)box(c,6+i*17,36-i*13,14,21+i*13);
}
function mask(c){
  poly(c,[4,8,20,17,32,11,44,17,60,8,56,40,42,55,22,55,8,40]);
  for(const m of [false,true])at(32,30,1,()=>{
    flat(K,4,-1,20,-9,20,2,13,7,5,7);flat(Y[4],8,1,17,-4,15,2,8,4);
  },0,m);
}
function stack(){
  for(let i=0;i<4;i++)box(i%2?O:Y,6+2*(i%2),44-i*10,42,10,3,1.5);
}
function rainbow(){
  for(let [j,c] of [R,Y,G,T,V].entries())rim(c,32,40,30-j*5,1);
  box(S,1,43,62,10);for(let x of [9,54])pin(x,48,3);
  glint(17,22,6);
}
function rocket(){
  poly(R,[24,29,12,41,12,52,32,44,52,52,52,41,40,29]);
  poly(S,[32,2,40,13,43,28,40,44,24,44,21,28,24,13]);
  poly(R,[32,2,41,16,23,16],1.4);oval(T,32,27,6);box(D,23,40,18,6);
  poly(Y,[26,47,38,47,32,62],1.5);
}
function lens(x,y,r,c=T,a=-40){
  at(x,y,r/18,()=>{box(O,-5,13,10,24);rim(S,0,0,20);oval(c,0,0,14);glint(-6,-5,5);},a);
}
function card(x,y,c,a,v){
  at(x,y,1,()=>{
    box(I,-15,-21,30,42,4);rays(c,0,0,11,6,v||4,-90,1);
    rect(c[1],-11,-16,4,5);rect(c[1],7,11,4,5);
  },a);
}
function orbit(c){
  for(const a of [0,60,120])at(32,32,1,()=>{
    oval(c,0,0,30,10,1.4);oval(D,0,0,25,6,0);
  },a);
  oval(V,32,32,12);glint(29,28,5);
}
function mallet(c=S){
  at(30,33,1,()=>{
    box(O,-5,-12,10,43);box(c,-22,-23,44,18);
    for(let x of [-24,15])box(c,x,-25,10,22);
  },38);
}
function target(){
  for(let i=0;i<4;i++)rim(i%2?I:R,32,32,25-6*i,1);
  for(let a=0;a<360;a+=90)at(32,32,1,()=>box(D,-2,-31,4,19,1,1),a);
}
function diamondPair(c,d){
  poly(c,[16,6,32,32,16,58,1,32]);poly(d,[48,6,63,32,48,58,32,32]);
}
function anvil(){
  poly(S,[3,12,56,12,60,26,43,32,39,42,51,49,51,56,13,56,13,49,25,42,21,31,11,28,4,21]);
  line(W,2,9,15,52,15);pin(32,24);
}
const first={
  cherry_pop(){rays(O,34,31,32,20,10);face(30,31,.76,cherry);spark(57,18,7);},
  golden_bell(){wingsBadge(bell,I);spark(46,7);},
  lucky_seven(){face(32,32,.89,seven,-10);spark(11,51,10);spark(10,9,6);},
  diamond_cut(){face(23,37,.74,()=>gem(T));pipe(S,6,30,45,55,9);box(O,47,4,15,13);glint(31,45);},
  clover_luck(){face(32,32,.93,clover,36);spark(47,12,10);spark(14,43,7);},
  nudge_master(){reel(31,31,1.13,S);arrow(16,24,.89,T,-90);arrow(47,40,.89,Y,90);pin(31,32,5);},
  miser(){box(S,6,9,52,47,6);box(D,12,15,40,35);box(Y,43,22,8,20);coin(27,33,13);money(27,32,.55);},
  last_stand(){
    shield(R);
    box(Y,4,5,56,10,3);box(R,9,8,36,4,0,0);
    flame(32,34,.64);spark(53,7,9);
  },
  pair_boost(){pair(B);bolt(33,33,.73);},
  triple_crown(){face(16,37,.43,crown,-20);face(48,37,.43,crown,20);face(32,21,.55,crown);},
  golden_touch(){coin(22,37,18);coin(40,23,18);money(40,22,.85);glint(52,12);},
  center_amp(){
    box(S,1,21,62,22,4);chain(32,32,24,V);rim(V,32,32,15);
    rays(Y,32,32,11,6,4,45,1);glint(29,29);
  },
  rainbow,
  high_roller(){box(D,13,7,38,44,4);box(R,12,31,40,10);star(32,27,.43);box(S,3,43,58,10);},
  spin_addict(){dial(30,32,26,R,21);bolt(45,30,1);},
  chain_reactor(){bomb();rays(O,30,39,15,7,7,0,1.2);glint(30,39,10);},
  compound_wizard(){poly(V,[6,48,20,20,48,3,40,20,52,48]);box(Y,14,37,35,9);box(V,2,45,60,11);spark(30,26,8);glint(55,11);},
  neon_overdrive(){box(V,3,9,58,47,8);box(D,9,15,46,34,3);wave(32,T);rect(H[4],19,51,26,2);},
  midas_touch(){glove(Y);coin(25,34,12);spark(5,16,9);},
  all_in_jackpot(){box(Y,1,10,62,44,6);box(D,5,15,54,32);for(let i=0;i<3;i++)face(15+i*17,31,.29,seven);for(let i=0;i<5;i++)dot(W,12+i*10,51,1.5);},
  glass_alchemist(){flask(B);spark(49,21,9);face(32,41,.32,()=>gem(T));},
  symmetry_mirror(){oval(Y,24,30,20,26);oval(B,24,30,15,21,1);box(S,32,6,21,50);flat(B[5],36,37,49,18,49,32,36,50);pin(42,12);},
  stash_hoarder(){storage();coin(49,46,13);money(49,45,.53);},
  fusion_reactor(){orbit(T);face(32,33,.48,()=>gem(V));},
  curse_eater(){mask(V);poly(K,[14,41,31,37,50,41,41,55,22,55],0);flat(W,17,41,26,40,21,49);flat(W,38,40,47,41,42,49);spark(31,51,6,H);},
  debt_collector(){face(25,30,.84,()=>page(I),-9);rect(R[2],10,17,25,5);coin(45,43,18);money(45,42,.85);},
  crown_tax(){coin(32,40,21);money(32,41);face(32,18,.68,crown);},
  lemon_battery(){battery(33,33,1.08,Y,-12);face(30,31,.73,lemon);bolt(47,33,.59,T);},
  flush_painter(){oval(I,28,34,26,22);for(let [i,c] of [R,Y,G,B].entries())oval(c,11+i*10,30-10*sin(i),5,5,1);pipe(O,5,28,55,56,10);poly(V,[24,42,34,48,22,58,13,57]);},
  edge_sniper(){target();pipe(S,3,5,57,57,5);poly(Y,[44,4,60,3,59,19]);},
  minimalist(){poly(S,[32,3,61,32,32,61,3,32]);poly(D,[32,10,54,32,32,54,10,32],1);poly(Y,[32,21,40,32,32,43,24,32],1);},
  first_strike(){face(33,31,1,rocket,35);line(Y[3],4,5,47,16,35);spark(49,18);},
  foil_smith(){face(24,40,.66,anvil);face(40,24,.74,()=>mallet(Y));spark(34,32,7,T);},
  vampire_reel(){reel(32,30,1.15,V);mask(D);for(let x of [20,43])poly(I,[x-5,37,x+6,37,x,54],1);oval(R,32,54,5,7,1.4);}
};
const second={
  cherry_chip(){chip(35,34,25,R);face(28,29,.71,cherry);},
  lemon_zest(){poly(Y,[6,20,52,9,55,25,46,38,31,43,16,39,6,30]);flat(I[5],9,22,50,12,47,24,36,35,25,34,14,29);for(let i of [17,30,42])line(Y[3],2,29,17,i,31);leaf(20,13,.92,20);poly(Y,[49,36,57,50,52,56,45,56,41,50]);},
  bell_chime(){face(23,29,.8,bell,-14);cross(46,42,.77,R,45);glint(52,13,8,Y[3]);},
  clover_coin(){face(25,27,.77,clover);coin(45,43,16);money(45,42,.65);},
  diamond_spark(){face(29,32,.91,()=>gem());spark(48,13,12);spark(10,40,8,T);},
  crown_glow(){rays(O,32,31,31,21,12);face(32,36,.78,crown);glint(32,14);},
  seven_chip(){chip(20,42,17,T);chip(37,27,24);face(37,27,.6,seven);},
  chip_starter(){chip(25,33,22,T);arrow(45,30,.84,Y);},
  high_card_aid(){card(26,31,R,-18);cross(46,43,.92,G);},
  one_pair_chip(){pair(R,.91);chip(32,44,15,Y);},
  two_pair_plus(){for(let x of [17,46])for(let y of [17,47])box(y<30?R:B,x-12,y-12,24,24,5);cross(32,32,1.07,Y);},
  triple_chip(){for(let [x,y,c] of [[18,40,B],[46,40,V],[32,18,Y]])chip(x,y,15,c);},
  flush_chip(){for(let i=0;i<4;i++)card(13+12*i,30+abs(i-1.5)*6,[B,T,G,V][i],(i-1.5)*22);spark(40,41,12);},
  red_power(){battery(30,31,.93,R,-55);flame(43,38,.7);},
  yellow_power(){box(Y,10,9,44,48,9);box(D,15,14,34,38);bolt();spark(55,10,7);},
  left_anchor(){rim(Y,31,11,8);dot(K,31,11,3);poly(S,[27,16,36,16,36,46,49,39,45,36,60,29,59,46,54,43,32,60,10,43,5,46,4,29,18,36,14,39,27,46]);box(Y,12,20,39,7);},
  mid_core(){poly(S,[4,32,17,8,47,8,60,32,47,56,17,56]);chain(32,32,19,B);oval(T,32,32,10);},
  piggy_bank(){pipe(H,3,49,29,58,22,56,16);box(H,10,22,43,29,9);for(let x of [17,40])box(H,x,49,8,7,1,1);poly(H,[14,26,10,14,28,22]);box(H,2,33,13,11);dot(K,21,32,3);rect(K,29,24,14,3);coin(37,12,9);},
  nudge_chip(){poly(T,[17,3,32,29,31,45,24,54,10,54,3,45,3,32]);chip(43,38,17,B);arrow(42,35,.53,Y,-90);},
  spare_spin(){pipe(T,7,51,21,41,10,19,11,9,24,11,44,28,53,48,47,54,35);poly(T,[35,32,60,28,55,54]);cross(29,30,.74,Y);},
  neighbor_match(){links(32,31,.99,T,-39);spark(12,10,7);},
  odd_reels(){box(D,3,10,58,44);for(let i=0;i<5;i++)box(i%2?S:Y,6+11*i,i%2?22:15,8,i%2?20:34,2,1);},
  even_reels(){pipe(S,9,4,32,60,32);for(let x of [19,45])tube(T,x,32,.84);pin(32,32);},
  foil_collector(){for(let i=0;i<3;i++)face(23+9*i,32,.75,()=>page([Y,B,V][i]),-20+i*16);spark(39,31,14,T);glint(39,31,8);}
};


function home(c){
  poly(c,[3,26,32,3,61,26,54,26,54,57,10,57,10,26]);box(D,14,27,36,26);dot(Y[4],32,18,4);
}
function book(c=I){
  box(O,3,13,58,41);
  for(const m of [false,true])at(32,31,1,()=>{
    poly(c,[0,-15,9,-20,26,-20,26,18,10,18,0,22],1.6);
    for(let y of [-11,-4,3,10])rect(c[1],5,y,15,2);
  },0,m);
}
function pass(c,a=0,x=32,y=32,s=1){
  at(x,y,s,()=>{
    poly(c,[-27,-16,27,-16,27,-6,21,0,27,6,27,16,-27,16,-27,6,-21,0,-27,-6]);
    for(let i=-14;i<16;i+=7)rect(c[0],10,i,2,4);
    rays(Y,-5,0,11,6,5,-90,1);
  },a);
}
function booster(x,y,s,a){
  at(x,y,s,()=>{
    for(let i=0;i<3;i++)at(0,-16+16*i,1,()=>poly([T,B,V][i],[-22,10,-22,-1,0,-12,22,-1,22,10,0,0]),0);
  },a);
}
function echo(x,y,c,a){
  at(x,y,1,()=>{
    for(let i=0;i<2;i++)pipe(c,3,10+i*9,-11-6*i,16+i*9,0,10+i*9,11+6*i);
  },a);
}
const third={
  cherry_jam(){box(H,11,18,42,40,9);box(Y,9,10,46,12);for(let i=16;i<50;i+=7)rect(O[1],i,13,2,6);box(I,13,26,38,23);face(32,34,.49,cherry);leaf(33,7,.72);},
  cool_circuit(){for(let i=0;i<3;i++)at(32,32,1,()=>{pipe(T,3,-26,0,26,0);for(let x of [-24,24])pin(x,0,4,B);},60*i);face(32,32,.62,()=>gem());},
  fullhouse_amp(){home(R);wave(40,Y);},
  reel_trimmer(){press(S);reel(32,32,.7,Y);arrow(8,31,.54,R);arrow(56,31,.54,R,180);},
  ticket_broker(){pass(B,16,31,23);pass(I,-20,32,39);},
  voucher_chip(){
    face(28,35,.82,()=>cpu(V));pass(Y,23,45,18);
    face(27,36,.56,crown);
  },
  interest_coil(){coil(26,36,.92,O,90);coin(45,27,14);money(45,26,.65);cross(41,7,.56,G);},
  combo_scholar(){book();lens(40,34,13,T);dot(W,42,34,2);},
  streak_capacitor(){tube(B,18,32,.84);tube(R,46,32,.84);bolt(31,32,1,Y,15);},
  boss_hunter(){target();face(32,32,.68,crown);line(K,2,32,2,32,16);},
  left_retrigger(){reel(40,32,1.1,B);arrow(26,32,.91,Y,180);pipe(T,4,11,14,5,32,11,50);},
  right_retrigger(){reel(22,32,1.1,R);arrow(38,32,.91,Y);pipe(T,4,53,14,59,32,53,50);},
  cherry_xmult(){orbit(R);face(32,31,.69,cherry);cross(51,45,.58,T,45);},
  lemon_xmult(){tube(Y,32,32,1,-35);face(32,32,.7,lemon);bolt(17,18,.66,T,30);},
  bell_resonance(){echo(29,32,T,0);echo(35,32,T,180);face(32,32,.69,bell);},
  clover_xmult(){face(32,32,.98,clover);cross(32,32,.99,Y,45);},
  diamond_prism(){for(let [i,c] of [R,Y,T,V].entries())pipe(c,4,29,32,60,9+15*i);face(21,32,.68,()=>gem());},
  crown_monarch(){mask(R);face(32,19,.84,crown);poly(Y,[26,44,38,44,32,60]);},
  twopair_xmult(){for(let y of [17,46])links(32,y,1,y<30?R:B);cross(32,32,.72,Y,45);},
  fullhouse_xmult(){home(V);for(let [x,y] of [[21,34],[31,34],[41,34],[25,45],[37,45]])oval(T,x,y,4,4,1);},
  nudge_overdrive(){tube(R,15,32,1);booster(42,32,.84,0);},
  no_nudge_zen(){chain(32,32,26,T);for(let i of [-1,1])poly(G,[32,53,32+i*23,43,32+i*26,21,32,34]);poly(Y,[32,5,43,28,32,52,21,28]);},
  rich_multiplier(){stack();coin(45,29,17);cross(45,28,.52,R,45);},
  poly_conductor(){poly(T,[4,19,32,4,60,19,60,47,32,61,4,47]);poly(V,[5,20,32,35,32,60,5,46],1);poly(B,[4,19,32,4,60,19,32,35],1);bolt(33,32,.8);},
  foil_overclock(){dial(30,32,27,Y,-50);face(39,44,.64,()=>gem(T));},
  stash_reactor(){storage(B);bolt(32,32,.84);},
  first_xmult(){wings(R);sword(32,33,1.1,S);spark(17,22);},
  symmetry_xmult(){diamondPair(T,V);line(K,4,32,2,32,62);line(I[4],2,31,4,31,60);spark(32,32,10);},
  rainbow_xmult(){
    face(32,24,.82,rainbow);box(S,1,41,62,11);
    reel(32,45,.9,I,90);cross(32,45,.6,V,45);
  },
  elite_slayer(){shield(V);sword(35,31,1.13,Y,29);spark(12,19,7,T);}
};
function flaskDrop(x,y,c=T,s=1){
  at(x,y,s,()=>{poly(c,[0,-24,14,2,13,13,6,18,-6,18,-13,13,-14,2],1.8,'ball');line(W,2,-8,4,-5,-3);});
}
function barrel(x,y,s,c){
  at(x,y,s,()=>{box(c,-18,-21,36,42,4);for(let i of [-23,-6,13])box(S,-21,i,42,9,2,1.5);},0);
}
function bridge(x,y,c,a){
  at(x,y,1,()=>{pipe(c,4,-23,8,-23,-8,-10,-8,10,8,23,8,23,-8);pin(-23,8,4);pin(23,-8,4);},a);
}
function tape(c=V){
  poly(c,[6,5,46,5,58,17,58,58,6,58]);
  box(S,16,5,28,20,1);rect(K,34,9,6,13);
  box(I,13,32,38,26);for(let y of [38,44,50])rect(I[1],19,y,25,2);
}
function glass(c=B){
  oval(S,32,32,26,26);oval(c,32,32,20);line(W,3,19,30,22,24,27,21);glint(38,41);
}
const machines={
  dual_motor(){motor(30,17,.89,B);motor(34,47,.89,R);},
  turbo_motor(){motor(31,33,.94,S,-25);dial(26,32,20,R,12);pipe(O,4,41,44,53,54,59,52);},
  fine_control(){box(D,5,7,54,50);for(let [i,y] of [19,38,29].entries()){box(S,14+15*i,12,5,39,1,1);box([Y,T,R][i],10+15*i,y,13,10,2,1);}},
  solo_drive(){reel(32,32,1.1,Y);pipe(T,4,10,16,4,29,7,43);pipe(T,4,54,48,60,35,57,21);arrow(10,43,.45,T,65);arrow(54,21,.45,T,-115);pin(32,32,6);},
  hold_control(){pipe(S,7,16,32,16,14,24,6,40,6,48,14,48,32);box(Y,8,24,48,34);for(let x of [21,35])box(D,x,31,8,21,1,1);},
  auto_lube(){pipe(S,4,9,21,2,24,3,39,12,41);poly(G,[10,20,34,20,54,7,60,11,38,35,37,47,9,47]);box(S,12,12,20,9);flaskDrop(53,46,T,.69);},
  inertia_motor(){booster(29,34,1.07,90);for(let y of [12,53])line(O[3],4,3,y,21,y);},
  backup_drive(){motor(30,41,.91,V);arrow(43,13,.68,T);pipe(T,3,6,33,7,19,14,13,30,13);},
  resonance_amp(){echo(32,32,V,0);echo(32,32,V,180);toothed(32,32,16,Y,7);},
  transmission(){toothed(18,22,17,S,7);toothed(45,44,16,T,7);arrow(46,11,.62,Y);arrow(17,53,.59,O,180);},
  gear_dynamo(){toothed(32,32,30,B);bolt(32,31,.84);},
  fine_clutch(){pipe(S,7,3,32,61,32);for(let x of [18,45])box(x<25?O:T,x-6,12,12,40);bridge(32,32,Y,-35);},
  chain_drive(){pipe(D,16,16,47,49,15);pipe(S,3,15,41,44,13);toothed(16,47,15,Y,6);toothed(48,15,15,Y,6);},
  reverse_amp(){toothed(28,37,24,R);pipe(G,7,57,30,47,13,24,10);poly(G,[4,14,25,2,23,25]);},
  island_circuit(){for(let m of [false,true])at(32,32,1,()=>{pipe(m?R:T,4,-25,-17,-11,-17,-11,17,-25,17);pin(-25,-17,5);pin(-25,17,5);},0,m);pipe(Y,4,-3+32,58,36,6);},
  reverse_cpu(){face(39,32,.86,()=>cpu(B));arrow(25,32,1.19,I,180);},
  parallel_cpu(){cpu(G);arrow(32,24,.73,Y);arrow(32,41,.73,T);},
  upper_sensor(){box(S,5,23,54,34);oval(T,32,39,12);dot(K,32,40,6);arrow(32,15,.71,T,-90);},
  lower_sensor(){box(D,6,5,52,35);for(let x of [17,32,47])oval(O,x,22,6,11,1);arrow(32,47,.73,Y,90);},
  variable_bus(){for(let i=0;i<3;i++){let y=13+19*i;pipe([R,Y,T][i],5,6,y,20,y,44,64-y,58,64-y);pin(6,y,4);pin(58,y,4);}},
  center_focus(){reel(32,32,1.16,Y);arrow(9,32,.52,R);arrow(55,32,.52,R,180);face(32,31,.31,seven);},
  dual_reader(){box(S,5,10,54,44);for(let x of [16,36])poly(T,[x,17,x+16,32,x,47]);},
  forecast_sensor(){eye(V);face(32,33,.45,()=>gem(Y));},
  memory_core(){tape();dial(46,45,15,Y,-90);},
  symbol_copier(){card(20,25,B,-12);card(43,40,B,12);arrow(44,13,.61,T);},
  wild_amp(){sword(34,31,1.05,V);spark(15,17,14,T);spark(52,49,10);},
  conversion_dynamo(){box(T,4,13,56,38);spark(17,30,14,I);bolt(45,31,.95,Y);},
  record_circuit(){tape(G);rim(D,40,41,21);rim(S,40,41,14);oval(R,40,41,8);},
  adaptive_memory(){bars(T);face(22,39,.73,tape);arrow(41,19,.81,Y,-45);},
  enhance_copier(){box(V,4,5,36,38);spark(21,22,13);box(T,23,21,37,38);spark(42,40,13);},
  full_restore(){chain(32,32,26,T);for(let x of [15,31])poly(Y,[x,32,x+17,20,x+17,44],1.3);arrow(12,12,.54,I,-45);}
};
const energy={
  micro_gen(){box(S,22,2,20,9);box(G,11,11,42,47,6);bolt(32,34,.68);},
  reel_gen(){reel(18,29,1.06,T,-9);reel(45,33,1.06,I,8);bolt(32,31,.74);},
  nudge_gen(){arrow(21,32,1.18,T,-90);bolt(45,35,.91,Y);},
  jackpot_gen(){rays(Y,32,32,30,21,12);face(32,32,.69,seven);},
  power_bank(){tank(T);},
  super_bank(){shield(T);tube(V,32,30,.7);bolt(32,29,.54,I);},
  power_amp(){booster(23,32,1,0);bolt(42,32,.99);},
  electric_motor(){motor(32,31,1.04,B);coil(24,34,.71,O);bolt(46,25,.76,T);},
  electric_control(){poly(T,[13,10,51,10,62,50,52,55,40,40,24,40,12,55,2,50]);cross(17,26,.49,S);oval(R,47,24,5);bolt(32,34,.73);},
  discharge(){rays(V,32,32,30,19,9);rim(D,32,32,21);bolt(32,32,1.13,Y,7);},
  compound_plant(){box(S,8,5,12,42);box(S,26,9,11,32);poly(B,[3,30,20,22,20,30,36,22,36,30,57,20,57,56,3,56]);bolt(39,38,.73);rect(T[4],8,38,11,9);},
  heat_gen(){
    box(D,6,42,52,18,4);
    for(let x=9;x<=50;x+=10)box(S,x,39,6,18,1,1);
    flame(32,26,.84);box(O,12,48,40,7,1,1);glint(30,36,5);
  },
  friction_gear(){toothed(25,28,24,S);flame(43,40,.76);},
  overvoltage(){coil(33,33,.86,B);bolt(26,31,1.08,R,-5);spark(53,12);},
  thermo_gen(){tube(R,16,32,.89);tube(B,48,32,.89);flame(15,31,.41,O);bolt(48,31,.5);arrow(32,31,.41,I);},
  cooling_fan(){fan(T,5);},
  cooling_turbine(){rim(D,32,32,29);face(32,32,.88,()=>fan(B,8));bolt(32,32,.59);},
  overclock(){
    box(S,27,5,10,12);box(R,21,0,22,8);
    dial(32,36,25,O,-28);flame(16,45,.65);
  },
  runaway(){rays(R,32,32,31,18,9);flame(32,31,.82,O);},
  heat_bank(){barrel(32,32,1.11,O);flame(32,30,.6);},
  immortal_engine(){pipe(V,10,31,34,16,21,4,31,8,44,17,45,48,20,60,28,59,41,47,45,31,33);flame(32,24,.78);},
  critical_mass(){rays(O,32,32,32,15,8,22);chain(32,32,20,R);oval(Y,32,32,11);glint(29,28,6);}
};
Object.assign(Jokers,first,second,third,machines,energy);


function clock(c=R){
  chain(32,32,27,c);rim(I,32,32,19,1);
  line(K,4,32,17,32,32,45,36);pin(32,32,4,c);
}
function grip(c=R){
  box(S,22,23,20,34);box(D,12,44,40,14);
  box(S,3,14,58,22,6);box(c,10,4,44,35,9);
  for(let x of [18,26,34,42])box(c[1],x,16,4,16,1,0);
  line(c[5],3,15,12,18,9,35,9);
}
function wand(){
  pipe(V,8,10,55,43,21);pipe(B,5,9,44,27,26);spark(42,20,18,Y);glint(42,20,9);spark(12,13,7,T);spark(50,48,9,H);
}
function barrier(){
  pipe(R,6,11,53,53,11);
  for(const i of [0,180])at(32,32,1,()=>pipe(R,4,0,-28,16,-23,25,-13,28,0,24,15),i);
}
function field(){
  poly(S,[6,4,21,4,21,35,26,43,38,43,43,35,43,4,58,4,58,40,52,51,42,58,22,58,12,51,6,40]);
  for(let x of [5,42])box(R,x,4,17,18);
  bolt(32,18,.49,Y);
}
function key(c=Y){
  pipe(c,9,18,44,52,10);pipe(c,6,41,22,47,28);pipe(c,5,49,15,56,21);
  rim(c,16,47,14);rim(D,16,47,6,1.3);
}
function crate(c=O){
  box(c,6,8,52,50);box(D,11,14,42,39);pipe(c,6,14,17,49,49);pipe(c,6,14,48,49,17);
  for(let x of [6,44])for(let y of [8,45])box(S,x,y,14,13,2,1);
}
function forge(c=O){
  poly(S,[6,56,6,17,17,6,47,6,58,17,58,56]);
  box(D,13,19,38,35,6);rect(K,13,11,38,4);flame(32,35,.66,c);box(c,4,51,56,8);
  for(let x of [10,54])pin(x,55,2);
}
function oven(){
  box(D,7,6,50,52,7);box(O,13,10,38,43,6);box(R,18,16,28,34,4);flame(32,34,.53,O);
  for(let x of [5,51])for(let y of [16,31,46])box(S,x,y,9,7,2,1);
}
function mirror(){
  poly(S,[10,12,32,1,54,12,54,52,32,63,10,52]);poly(B,[15,16,32,7,49,16,49,48,32,57,15,48],1);
  flat(T[5],16,37,37,11,43,14,17,46);arrow(25,30,.9,Y,180);glint(41,16);
}
function cart(c=R){
  box(I,9,19,46,39);box(D,16,30,18,23);box(T,37,31,13,14);
  for(let i=0;i<5;i++){let x=3+i*12;poly(i%2?I:c,[x+5,7,x+13,7,x+12,23,x+9,27,x+4,27,x,23],1.3);}
}
function switcher(){
  for(let i=0;i<3;i++)box([T,Y,H][i],7,8+17*i,33,13,3,1.6);
  arrow(50,20,.71,T,-90);arrow(50,45,.71,O,90);
}
const Bosses={
  heavy_lever(){face(23,32,.84,grip,-12);arrow(49,38,.9,O,90);},
  no_cherry(){face(32,32,.82,cherry);barrier();},
  less_spin(){clock(O);box(R,20,34,40,14);rect(W,26,39,28,4);},
  tax_man(){mask(D);coin(32,44,17);money(32,43,.7);},
  edge_lock(){reel(32,32,.91,I);for(let x of [8,56]){tube(R,x,32,.6);rect(Y[5],x-3,23,6,18);}},
  overheat(){coil(32,33,1,R);flame(32,26,.93);},
  static_noise(){box(S,4,7,56,47,6);box(D,9,12,46,36);for(let i=0;i<4;i++)line(i%2?T[4]:R[4],2,12,17+8*i,23,17+8*i,27,21+8*i,41,21+8*i,44,17+8*i,51,17+8*i);pin(18,54);pin(46,54);},
  high_voltage(){shield(O);bolt(32,29,.89);},
  locked_reel(){reel(33,31,1.1,B);face(30,41,.71,machines.hold_control);},
  magnet:field,mirror,
  generator(){toothed(32,32,28,Y,10);oval(T,32,32,18);bolt(34,31,.76,I);},
  furnace:oven,
  clock:()=>{clock(B);box(O,23,1,18,7);arrow(49,43,.6,R,75);},
  echo(){poly(V,[4,24,15,24,33,8,33,56,15,39,4,39]);box(S,4,22,9,21);echo(34,32,T,0);},
  mutator(){face(19,17,.49,()=>gem(T));face(46,46,.53,seven);arrow(17,47,.71,V,46);arrow(48,15,.71,T,43);},
  switch:switcher,
  clutch(){box(S,3,26,58,12);for(let x of [13,39])box(x<30?R:G,x,10,12,44);arrow(32,7,.55,Y);},
  resonance(){for(let x of [17,47])rim(V,x,32,15);wave(31,Y);},
  chameleon(){poly(G,[4,24,23,6,43,12,60,35,41,36,41,52,30,60,10,56,6,44,17,34]);oval(Y,24,22,12);dot(K,27,20,6);glint(24,17,4);line(K,3,10,30,36,34,36,47,23,52,16,45,25,41);for(let i=0;i<3;i++)line([T[3],V[3],H[3]][i],3,37+6*i,16+6*i,39+6*i,29);},
  overdrive(){dial(25,32,23,R,-30);booster(43,32,.87,90);}
};
const Events={
  fusion_forge(){face(30,39,.87,anvil);face(25,17,.58,()=>mallet(S),-72);bolt(43,25,.74,Y,23);},
  upgrade_altar(){poly(V,[9,55,19,32,45,32,55,55]);box(Y,6,48,52,9);arrow(32,20,.98,T,-90);spark(10,18);},
  gambler_anvil(){face(32,43,.8,anvil);at(27,19,1,()=>{box(R,-15,-15,30,30);for(let [x,y] of [[-8,-8],[8,-8],[0,0],[-8,8],[8,8]])dot(W,x,y,2.6);},-16);},
  dismantle_bench(){box(S,3,47,58,9);toothed(18,32,14,O);sword(40,26,.78,T,42);line(R[3],4,48,7,56,15);},
  black_market(){poly(V,[2,57,10,20,31,4,48,13,61,57]);face(32,33,.7,()=>mask(D));coin(48,46,11);},
  overclock_bench(){cpu(D);dial(32,32,22,R,5);spark(53,13,9);},
  scrap_salvage(){pipe(S,6,38,36,32,41,20,42,13,33,17,22,27,20,27,6);pin(27,5,5,Y);toothed(41,43,17,T);},
  gear_forge(){toothed(26,37,24,Y);face(38,22,.82,()=>mallet(T),-5);},
  special_mod(){box(B,7,7,50,50,7);box(D,12,12,40,40);spark(32,32,22);glint(31,30,10);spark(55,10,8,T);},
  power_plant(){box(S,5,41,54,15);tube(B,16,25,.81);tube(T,48,25,.81);bolt(32,29,.96,Y);},
  hot_foundry:()=>forge(O),
  copy_factory(){press(T);for(let x of [19,44])box(B,x-9,24,18,21);arrow(32,34,.55,Y);},
  circuit_lab(){face(24,32,.74,()=>flask(G));face(42,33,.79,()=>flask(V));spark(35,10,8);},
  reverse_lab(){face(24,28,.78,()=>cpu(B));lens(36,36,15,T);arrow(34,35,.46,Y,180);},
  reel_expand(){for(let x of [13,32,51])reel(x,35,.69,T);cross(32,14,.7,G);},
  reel_compress(){reel(32,31,1,Y);arrow(13,30,.74,O);arrow(51,30,.74,O,180);},
  transmutation(){face(32,34,.78,()=>flask(V));arrow(13,44,.72,T,-92);arrow(52,19,.73,R,90);},
  machine_forge(){toothed(22,25,20,S);toothed(45,42,17,O);bolt(32,31,.85,Y,14);},
  tech_supply(){crate(B);star(32,32,.76);box(Y,27,6,10,10);}
};
const Tickets={
  clone_center(){pass(T,-18,26,30);pass(B,15,36,37);for(let x of [26,40])rim(T,x,37,7);},
  poly_beam:wand,
  midas_ticket(){pass(Y,-22,30,33);coin(43,40,15);money(43,39,.72);},
  nudge_battery(){battery(26,35,.94,G,-28);arrow(47,31,.81,Y,-90);},
  golden_lever(){face(32,31,.89,()=>grip(Y),20);spark(9,17);glint(46,11);}
};
function logo(){
  for(let i=0;i<3;i++){
    const x=1+i*18;
    poly([R,Y,T][i],[x+12,9,x+28,9,x+16,55,x,55],1.4);
    line(W,2,x+14,13,x+21,13);
  }
}
const UI={chip:()=>chip(),logo};
const Panel={
  sync(){toothed(19,40,16,T);toothed(45,26,16,S);arrow(14,12,.61,Y);arrow(50,52,.61,Y);},
  reverse(){toothed(32,31,20,R);arrow(21,9,.82,T,180);arrow(42,54,.82,Y);},
  accelerate(){toothed(20,32,19,O);for(let x of [27,44])poly(Y,[x,15,x+10,15,x+21,31,x+10,49,x,49,x+11,31],1.5);},
  reduce(){toothed(27,25,22,B);dial(41,41,17,Y,150);},
  clutch(){pipe(S,8,4,32,60,32);for(let x of [18,46])tube(x<24?T:O,x,32,.77);pin(32,32,5,Y);},
  replica(){reel(16,31,.83,V);reel(49,31,.83,V);arrow(32,32,.68,T);},
  generator(){toothed(26,30,25,G);bolt(41,27,.96);},
  resonance(){echo(32,32,Y,0);echo(32,32,Y,180);oval(V,32,32,12,18);glint(30,26);},
  foil(){page(S);spark(25,31,13,T);},
  mult(){cross(32,32,1.42,R);},
  glass(){prism();line(K,3,30,14,22,30,37,39,26,51);},
  gold(){coin(32,32,26);money(32,31,1.3);},
  poly(){diamondPair(H,T);spark(32,32,13,Y);},
  holo(){poly(V,[5,32,32,4,59,32,32,59]);glint(31,31,17);},
  wild(){star(32,32,1.1,V);glint(32,32,15);},
  battle(){sword(32,32,1.18);},
  elite(){wings(R);sword(32,32,1.1,Y,0);},
  shop:()=>cart(T),
  workshop(){mallet(O);},
  event(){box(V,8,6,49,52,10);pipe(I,6,21,20,26,15,38,15,43,22,43,28,32,34,32,37);oval(Y,32,47,4);},
  boss(){mask(R);face(32,14,.52,crown);},
  extra_nudge(){barrel(24,34,.93,G);flaskDrop(44,39,Y,.86);},
  extra_spin(){motor(31,34,1.04,Y,-18);cross(40,21,.87,G);},
  vip_discount(){pass(V,-13);face(29,28,.56,crown);},
  common(){box(S,5,12,54,40,10);pin(32,32,12);},
  uncommon(){shield(B);diamondPair(T,B);},
  rare(){wings(V);star(32,33,.83,H);},
  legendary(){rays(Y,32,32,32,22,10);face(32,33,.8,crown);},
  power(){bolt(32,32,.99,T);},
  heat(){flame(32,32,1,O);},
  nudge(){arrow(18,32,1.01,T,-90);arrow(46,32,.99,S,90);},
  stash:()=>storage(O),
  settings:()=>toothed(32,32,27,S),
  codex(){book(T);rect(Y[4],35,14,8,29);},
  ticket(){pass(I,-12);},
  handle:()=>grip(R)
};

const root=process.argv[2]||'Art';
const ids=group=>readFileSync(join(root,'Data','DT_'+group+'.csv'),'utf8').trim().split(/\r?\n/).slice(1).map(line=>line.split(',')[0]);
const all=new Map();
function emit(group,items,names){
  assert.deepEqual(Object.keys(items).sort(),[...names].sort(),group);
  const dir=join(root,group+'SVG');mkdirSync(dir,{recursive:true});
  for(const [key,draw] of Object.entries(items)){
    const name='T_'+group+'_'+key+(['Joker','Event','Boss'].includes(group)?'_512':'');
    const data=raster(draw,group==='Sym'?56:55);
    assert(!all.has(name));
    assert(data.filter(Boolean).length>340 && data.every((c,i)=>!c||(i%64>0&&i%64<63&&i>=64&&i<4032)),name);
    all.set(name,data);
    svg(join(dir,key+'.svg'),data);
    if(group!=='Panel')png(join(root,'Textures',name+'.png'),data,64,8);
  }
}
function atlas(name,keys){
  assert.equal(keys.length,36);
  const data=[];
  for(let j=0;j<6;j++)for(let y=0;y<64;y++)for(let i=0;i<6;i++){
    const src=all.get(keys[i+j*6]);assert(src,keys[i+j*6]);
    data.push(...src.slice(y*64,y*64+64));
  }
  png(join(root,name+'.png'),data,384,4);
}
emit('Sym',Symbols,ids('Symbols'));
emit('Joker',Jokers,ids('Jokers'));
emit('Boss',Bosses,ids('Blinds').slice(9));
emit('Event',Events,ids('EventStations'));
emit('Ticket',Tickets,ids('Tickets'));
emit('UI',UI,['chip','logo']);
// Order is the UV contract with SlatroScreen.cpp.
const tiles='sync reverse accelerate reduce clutch replica generator resonance foil mult glass gold poly holo wild battle elite shop workshop event boss extra_nudge extra_spin vip_discount common uncommon rare legendary power heat nudge stash settings codex ticket handle'.split(' ');
emit('Panel',Panel,tiles);
atlas('SpriteAtlas',[...all.keys()].filter(name=>!name.startsWith('T_Panel_')&&
  !name.startsWith('T_Event_')&&!name.startsWith('T_Boss_')&&
  (!name.startsWith('T_Joker_')||ids('Jokers').slice(0,22).includes(name.slice(8,-4)))).sort());
atlas('PanelAtlas',tiles.map(k=>'T_Panel_'+k));

// A small cabinet for the launcher. Preserve the seven Windows icon sizes:
// bottom-up BGRA + AND mask at small sizes, lossless PNG from 64px onward.
const cabinet=raster(()=>{
  box(D,3,6,50,53,7);
  box(Y,5,5,46,48,5);
  box(D,8,9,40,40,3,1);
  box(T,11,11,34,3,1,0);
  face(28,31,.56,seven);
  box(S,52,21,5,28,1,1);
  box(S,50,39,9,10);
  box(R,49,13,13,15,3);
  line(W,2,52,17,56,17);
  for(let i=0;i<3;i++)box([R,Y,T][i],13+11*i,53,8,4,1,1);
},55);
function dib(n){
  const stride=Math.ceil(n/32)*4;
  const data=Buffer.alloc(40+n*(4*n+stride));
  data.writeUInt32LE(40,0);
  data.writeUInt32LE(n,4);
  data.writeUInt32LE(n*2,8);
  data.writeUInt16LE(1,12);
  data.writeUInt16LE(32,14);
  data.writeUInt32LE(n*n*4,20);
  for(let y=0;y<n;y++)for(let x=0;x<n;x++){
    const row=n-1-y;
    const rgb=[0,0,0];
    let hits=0;
    for(let j=0;j<4;j++)for(let i=0;i<4;i++){
      const c=cabinet[64*floor((y+(j+.5)/4)*64/n)+floor((x+(i+.5)/4)*64/n)];
      if(!c)continue;
      for(let k=0;k<3;k++)rgb[2-k]+=parseInt(c.slice(2*k,2*k+2),16);
      hits++;
    }
    const offset=40+4*(row*n+x);
    if(!hits)data[40+n*n*4+stride*row+(x>>3)]|=128>>(x%8);
    else rgb.forEach((v,k)=>data[offset+k]=round(v/hits));
    data[offset+3]=round(255*hits/16);
  }
  return data;
}
const sizes=[16,24,32,48,64,128,256];
const header=Buffer.alloc(6+16*sizes.length);
header.writeUInt16LE(1,2);
header.writeUInt16LE(sizes.length,4);
let pos=header.length;
const images=sizes.map((n,i)=>{
  const frame=n<64?dib(n):png(null,cabinet,64,n/64);
  const at=6+i*16;
  header[at]=header[at+1]=n%256;
  header.writeUInt16LE(1,at+4);
  header.writeUInt16LE(32,at+6);
  header.writeUInt32LE(frame.length,at+8);
  header.writeUInt32LE(pos,at+12);
  pos+=frame.length;
  return frame;
});
const win=join(dirname(root),'Build','Windows');
mkdirSync(win,{recursive:true});
png(join(dirname(root),'SLATRO.png'),cabinet,64,8);
writeFileSync(join(win,'Application.ico'),Buffer.concat([header,...images]));
let best=[4096];
const silhouettes=new Set();
for(const [name,pixels] of all){
  const mask=pixels.map(p=>p?'1':'0').join('');
  assert(!silhouettes.has(mask),'Duplicate outline: '+name);
  silhouettes.add(mask);
}
for(const [key,a] of all)for(const [other,b] of all)if(key<other){
  let d=0;
  for(let i=0;i<a.length&&d<best[0];i++)d+=a[i]!==b[i];
  if(d<best[0])best=[d,key,other];
}
console.log('Distinct emblems',all.size,'closest pair • different pixels',best);
assert(best[0]>200);
