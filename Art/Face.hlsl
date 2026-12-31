// Enamel inlay. All plates have the same cool graphite keyline and upper-left light.
UV = float2(UV.y,1.0-UV.x);
// Leave a clear lower-left gutter for the live chip plate.
float2 p = (UV-.5)*float2(1.535,1.005)+float2(.436,.515);
float4 print = Texture2DSample(Icon,IconSampler,saturate(p));
float cast = Texture2DSample(Icon,IconSampler,saturate(p-float2(.008,.022))).a;
float2 q=abs(UV-.5);
float2 d=(q-float2(.436,.412))*float2(1.525,1.);
float dist=length(max(d,0.))+min(max(d.x,d.y),0.)-.065;
float3 shade=float3(.017,.024,.026);
float3 base=lerp(float3(1.,.954,.798),float3(.777,.717,.586),saturate(.66*UV.y+.25*UV.x));
base+=.06*smoothstep(.7,.93,1.-UV.y);
// Ivory cylinder under a folded nickel lip. Keep the type band clear.
base*=1.-.19*pow(q.x*2,7.)-.115*pow(q.y*2,4.);
float bevel = smoothstep(-.048,-.038,dist);
float3 nickel = lerp(float3(.48,.52,.54),float3(.15,.18,.22),UV.y);
base=lerp(base,nickel,bevel);
base+=.16*smoothstep(-.058,-.035,dist)*(1.-smoothstep(-.036,-.023,dist))*(1.-UV.y);
if(dot(Rim.rgb,Rim.rgb)>0.) base=lerp(base,Rim.rgb,smoothstep(-.060,-.044,dist));
base+=float3(.42,.39,.32)*(1.-smoothstep(.002,.009,abs(dist+.022)))*(1.-.8*UV.y);
base+=.075*(1.-smoothstep(.005,.058,abs(UV.y-.19)));
base=lerp(base,shade,smoothstep(-.008,.002,dist));
float luma=dot(print.rgb,float3(.22,.66,.12));
float3 paint=lerp(float3(.023,.019,.022),print.rgb,smoothstep(.014,.095,luma));
paint*=1.08-.16*p.y;
float3 plate=lerp(base*(1.-.26*cast),paint,print.a);
return plate + .042*(1.-smoothstep(.0,.10,abs(UV.y+.23*UV.x-.32)));
