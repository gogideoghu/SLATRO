// SLATRO cabinet, drawn at the HUD's native coordinates. Use Node 22.2+.
// The master plate and individual masks are sampled by FTable::Finish.
import {writeFileSync} from 'node:fs';
import {crc32,deflateSync} from 'node:zlib';
const W=1920,H=1080;
const pixels=Buffer.alloc(W*H*4);
const {min,max,abs,round,floor,hypot,sin}=Math;
const clamp=a=>min(1,max(0,a));
const channel=x=>round(min(255,max(0,x)));
function tint(a,v){
  return (channel((a>>16)*v)<<16)+(channel(((a>>8)&255)*v)<<8)+channel((a&255)*v);
}
const black=0x050a14,cyan=0x42f2dd,amber=0xffaf33,white=0xfff5d7;
function pixel(x,y,c,a=1){
  if(a<=0||x<0||x>=W||y<0||y>=H)return;
  const i=(x+y*W)*4;
  if(a<1&&pixels[i+3]){
    const b=(1-a)*pixels[i+3]/255;
    pixels[i]=round((pixels[i]*b+(c>>16)*a)/(a+b));
    pixels[i+1]=round((pixels[i+1]*b+((c>>8)&255)*a)/(a+b));
    pixels[i+2]=round((pixels[i+2]*b+(c&255)*a)/(a+b));
    pixels[i+3]=round(255*(a+b));
  }else{
    pixels[i]=c>>16;pixels[i+1]=c>>8;pixels[i+2]=c;
    pixels[i+3]=round(clamp(a)*255);
  }
}
function rect(x,y,w,h,c,a=1,r=0){
  for(let j=0;j<h;j++){
    const b=max(0,r-min(j,h-1-j));
    for(let i=b;i<w-b;i++)pixel(x+i,y+j,c,a);
  }
}
function line(x,y,tx,ty,c,a=1,w=1){
  const n=max(1,abs(tx-x),abs(ty-y));
  for(let i=0;i<=n;i++)rect(x+round((tx-x)*i/n),y+round((ty-y)*i/n),w,w,c,a);
}
const steel=[0x050913,0x283444,0x748598,0xc3dce5,0x99afbf,0x798d9f,0x5c7386,0x374457,0x142133,0x394756,0x52697c,0x152333,black];
const brass=[black,0x95461f,0xffcb67,0xffeca9,0xe6993f,0xb05a25,0x5c311d,0x351b1a,0xd88e38,black];
function luster(pos){
  const r=abs((pos+58)%322-161);
  return .76+.1*sin(pos*.021)+.49*clamp(1-r/49)+(r<13?.22:0)+(r>23&&r<28?.28:0);
}
// Mitred, polished bars. Dark inner return makes the glass sit below the rail.
function bezel(x,y,w,h,r,p,light=1){
  const m=p.length;
  for(let j=0;j<h;j++)for(let i=0;i<w;i++){
    const dx=min(i,w-1-i),dy=min(j,h-1-j);
    if(dx>=m&&dy>=m&&dx+dy>r+2*m)continue;
    const depth=min(dx,dy,round((dx+dy-r)*.72));
    if(depth<0||depth>=m)continue;
    const v=(dx<dy?j+30:i)+(x*3+y*7)%269;
    const exposure=dx<dy?(i<w/2?1:.79):(j<h/2?1:.68);
    const brush=.965+.049*sin(v*.33+depth*15)+.036*sin(v*.12-depth*26);
    pixel(x+i,y+j,tint(p[depth],light*exposure*luster(v)*brush));
  }
}
function glow(x,y,R,c,a){
  for(let j=-R;j<=R;j++)for(let i=-R;i<=R;i++){
    const f=clamp(1-hypot(i,j)/R);
    pixel(x+i,y+j,c,a*f*f);
  }
}
function lamp(x,y,c,lit=true){
  rect(x-8,y-7,17,17,0x8a9fb7,.74,4);
  rect(x-8,y-8,17,17,black,1,4);
  rect(x-5,y-5,11,11,tint(c,.52),1,3);
  if(!lit)return;
  glow(x,y,19,c,.52);
  rect(x-4,y-4,9,9,c,1,2);
  rect(x-3,y-3,6,5,white,1,1);
}
function strip(x,y,w,h,c){
  const tall=w<h,n=tall?h:w;
  rect(x-3,y-3,w+6,h+6,black,1,3);
  for(let i=-7;i<n+7;i++)for(let j=-6;j<12;j++){
    const d=max(0,-i,i-n,-j,j-5);
    const strength=(i%26<2?.57:1)*(.94+.06*sin(i*.1));
    const col=d>0?c:j===2?white:j===0||j===5?tint(c,.55):c;
    pixel(x+(tall?j:i),y+(tall?i:j),tint(col,strength),d?.35*(1-d/7)**2:1);
  }
}
function bolt(x,y){
  rect(x-7,y-7,15,16,black,1,4);
  rect(x-5,y-5,11,11,0x55647a,1,3);
  rect(x-4,y-5,9,7,0x9eafba,1,2);
  line(x-3,y-4,x+1,y-4,white,.9,2);
  line(x-3,y+2,x+2,y-3,black,1,2);
}
function glass(x,y,w,h,a=1){
  for(let j=0;j<h;j++)for(let i=0;i<w;i++){
    const u=i/w,v=j/h;
    const d=u+v*.42;
    const streak=(d>.26&&d<.35?.07:d>.37&&d<.389?.1:d>.88&&d<1.16?.032:0);
    const lip=clamp(1-min(i,w-1-i,j*.55,(h-1-j)*.72)/13);
    if(lip>0)pixel(x+i,y+j,black,a*.7*lip);
    pixel(x+i,y+j,0xb8e2ff,a*(streak+.103*clamp(1-v*2.8)));
  }
}
// Outside molding, nickel corner guards and the two enamel signal tubes.
bezel(17,4,1886,1045,35,steel,1.18);
bezel(30,17,1860,1019,26,[black,0x1e2d41,0x41516a,0x5b6e7b,0x182732,black]);
for(const x of [22,1892]){
  for(let i=0;i<3;i++)strip(x,116+298*i,6,230,[cyan,0xa085ff,amber][i]);
  for(const y of [77,380,676,968])bolt(x+3,y);
}
for(const x of [62,1593]){
  strip(x,8,265,6,cyan);
  strip(x,1039,265,6,amber);
}
for(let i=0;i<6;i++){
  const y=145+i*145;
  rect(505,y,24,139,black,1,6);
  bezel(506,y,22,138,6,steel.slice(0,8),.95);
  strip(514,y+13,6,111,i%3===2?0xbc7026:0x229387);
}
for(let n=0;n<4;n++){
  line(82,39+10*n,230,39+10*n,0x7fabbf,.28,2);
  line(230,39+10*n,263,72+10*n,0x7fabbf,.28,2);
  line(263,72+10*n,418,72+10*n,0x7fabbf,.28,2);
}
bezel(78,29,361,81,14,brass.slice(0,6),.85);
glass(86,35,348,67,.88);
// Recessed score window and the cartridge dock.
bezel(55,141,439,874,15,steel.slice(0,9),.94);
bezel(66,284,417,233,13,steel.slice(0,9),1.14);
glass(76,294,397,213,.78);
for(let y=302;y<501;y+=5)rect(81,y,387,1,0x000000,.11);
for(const x of [64,484])for(const y of [152,1001])bolt(x,y);
bezel(540,141,1324,184,15,steel.slice(0,9));
for(const x of [552,1851])for(const y of [154,309])bolt(x,y);
for(let i=0;i<5;i++){
  const cx=696+224*i;
  for(const d of [-1,1]){
    rect(cx+d*37-3,331,7,19,brass[3],.61);
    rect(cx+d*38-2,332,3,17,black,.6);
  }
}
// Central instrument plate, brass inserts, vias and button wells.
// Powder-coated plate, coarser than the chrome. Keep metal wear away from the glass.
rect(545,359,1198,550,0x112234,1,14);
for(const y of [366,841])for(let j=0;j<62;j+=2)for(let x=553;x<1733;x+=2){
  const grain=sin(15.19*x+26.23*j)*sin(x*1.109+j*3.407);
  const pool=clamp(1-abs(((x-584+224)%224)-112)/112);
  rect(x,y+j,2,2,tint(0x1c3547,.69+.17*grain+pool*.42));
}
bezel(540,354,1208,560,17,steel,1.18);
for(const cy of [397,871]){
  for(let i=0;i<5;i++){
    const cx=696+224*i;
    for(const side of [-1,1]){
      for(let j=0;j<4;j++){
        const start=cx+side*(65-j*13);
        const stop=cx+side*(94+j*5);
        const y=cy-30+j*3;
        const col=j%2?0x6288a1:0xb3985b;
        line(start,y,stop-18*side,y,col,.63,2);
        line(stop-18*side,y,stop,y+18,col,.63,2);
        line(stop,y+18,stop,cy+21-j*4,col,.63,2);
        rect(stop-2,cy+19-j*4,6,6,col,.84,2);
        rect(stop,cy+21-j*4,2,2,black);
      }
    }
    bezel(cx-88,cy-29,176,58,10,steel.slice(0,6),.94);
    if(i!==4){
      lamp(cx+112,cy-10,cy===397?amber:cyan);
      lamp(cx+112,cy+11,cy===397?amber:cyan,false);
      glow(cx+112,cy-10,35,cy===397?amber:cyan,.28);
    }
  }
}
// A continuous cast housing around five independent roller windows.
rect(563,428,1162,412,black,1,11);
bezel(563,428,1162,412,12,steel,1.22);
for(let i=0;i<5;i++){
  const x=584+224*i;
  // Clear out the roller opening. No static art obscures scoring labels.
  for(let y=440;y<828;y++)pixels.fill(0,(W*y+x)*4,(W*y+x+224)*4);
  glass(x,440,224,388,.76);
  for(let y=440;y<828;y++){
    const v=luster(y+65);
    for(let j=0;j<9;j++){
      pixel(x+j,y,tint(steel[12-j],v*.9));
      pixel(x+223-j,y,tint(steel[j],v*1.2));
    }
  }
  for(const y of [440,821]){
    for(let j=0;j<7;j++)rect(x+5,y+j,214,1,steel[y===440?j+6:8-j],.94);
    for(const dx of [9,215])bolt(x+dx,y+2);
  }
  for(const y of [558,704]){
    glow(x+10,y,20,amber,.45);
    glow(x+214,y,20,amber,.45);
  }
}
for(const x of [562,1726]){
  for(const y of [460,726])strip(x-3,y,6,82,amber);
}
// Lever slide. The moving shaft, button cap, state and travel stay live in Slate.
bezel(1756,354,108,560,12,brass,1.08);
for(const x of [1767,1853]){
  strip(x-3,437,6,146,amber);
  strip(x-3,678,6,146,amber);
}
for(let y=429;y<850;y+=11)rect(1784,y,52,2,0x3f5166,.36);
bezel(540,932,1324,84,14,steel.slice(0,7),.91);
// Paired chips in the finish: a dark cut with a narrow bright lip.
function nick(x,y,w,h){
  line(x,y,x+w,y+h,black,.65,2);
  line(x+1,y+2,x+w,y+h+2,0xe0f3ff,.52);
}
for(const [x,y,w,h] of [
  [166,29,23,-3],[175,32,7,-1],[422,32,4,-5],[1120,21,41,0],[1712,22,16,-3],
  [71,146,9,-2],[86,144,5,-1],[374,288,24,1],[400,288,6,-1],[68,486,6,-20],
  [585,155,10,-11],[598,152,6,-7],[1393,145,27,0],[1764,317,23,-3],
  [602,366,37,-7],[605,369,8,-2],[987,365,11,-5],[1472,359,38,1],[1725,360,5,3],
  [552,490,9,-26],[555,492,3,-8],[628,835,22,-2],[1069,836,39,1],[1621,837,9,-6],
  [1761,436,9,-12],[1761,749,6,-23],[1855,806,4,-16],[1740,884,3,-8],
  [801,907,23,0],[833,908,7,-2],[1232,939,26,-4],[1237,941,9,-3],
  [1861,1025,12,-4],[229,1027,16,0],[765,1030,39,-1],[808,1028,6,-1]
])nick(x,y,w,h);
// This small neutral lens is independently sampled on buttons and enamel plates.
for(let y=0;y<23;y++)for(let x=0;x<194;x++){
  const u=x/194,v=y/23;
  const glare=abs(u+.21*v-.32);
  const light=(y<2?.26:v<.42?.12*(1-v):0)+(glare<.034?.051:glare<.13?.025:0);
  const side=min(x,193-x);
  const shade=v>.63?(v-.63)*.66:0;
  if(side<4&&min(y,22-y)<2)continue;
  const brushed=.025*clamp(sin(floor(x*.42)*71.16+y*13.57)+.36);
  pixel(603+x,1055+y,0xfff9e0,light+(side<4?.09:0)+brushed);
  pixel(603+x,1055+y,black,shade);
}
const u32=v=>{const b=Buffer.alloc(4);b.writeUInt32BE(v);return b;};
function chunk(tag,body){
  const data=Buffer.concat([Buffer.from(tag),body]);
  return Buffer.concat([u32(body.length),data,u32(crc32(data))]);
}
const buf=Buffer.alloc((4*W+1)*H);
for(let y=0;y<H;y++)pixels.copy(buf,(4*W+1)*y+1,4*W*y,4*W*(y+1));
writeFileSync('Art/Cabinet.png',Buffer.concat([Buffer.from('89504e470d0a1a0a','hex'),
  chunk('IHDR',Buffer.concat([u32(W),u32(H),Buffer.from([8,6,0,0,0])])),
  chunk('IDAT',deflateSync(buf,{level:9})),chunk('IEND',Buffer.alloc(0))]));
