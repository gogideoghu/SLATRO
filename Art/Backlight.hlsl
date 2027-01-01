// Smoked porcelain with insulated silk-screened symbols. Relief is strongest
// on the crown, with enough light to read dark ink at the two outside rows.
UV=float2(UV.y,1.-UV.x);
float2 p=(UV-.5)*float2(1.48,.963)+float2(.465,.51);
float4 ink=Texture2DSample(Icon,IconSampler,saturate(p));
float2 edge=abs(UV-.5)*2.;
float k=max(edge.x,edge.y);
float pool=1.-smoothstep(.05,.66,length((UV-.5)*float2(1.1,.85)));
float3 face=lerp(float3(.023,.023,.032),float3(.19,.137,.086),pool);
face+=float3(.07,.058,.045)*exp(-abs(UV.y-.13)*13.);
face*=1.-.81*pow(k,7.);
float3 back=lerp(face,ink.rgb*1.36,ink.a);
back+=.055*(1.-smoothstep(.0,.11,abs(UV.y+.12*UV.x-.30)));
if(dot(Rim.rgb,Rim.rgb)>.0001) back=lerp(back,Rim.rgb,smoothstep(.88,.94,k));
return back;
