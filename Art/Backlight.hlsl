// Smoked porcelain with insulated silk-screened symbols. Relief is strongest
// on the crown, with enough light to read dark ink at the two outside rows.
UV=float2(UV.y,1.-UV.x);
float2 p=(UV-.5)*float2(1.48,.963)+float2(.465,.51);
float4 ink=Texture2DSample(Icon,IconSampler,saturate(p));
float2 edge=abs(UV-.5)*2.;
float k=max(edge.x,edge.y);
float cylinder=1.-.75*pow(abs(UV.y*2.-1.),2.);
float3 face=float3(.074,.067,.055)*cylinder;
face+=float3(.014,.015,.014)*(1.-UV.x);
face*=1.-.89*pow(k,8.);
float3 back=lerp(face,ink.rgb*1.46,ink.a);
if(dot(Rim.rgb,Rim.rgb)>.0001) back=lerp(back,Rim.rgb,smoothstep(.88,.94,k));
return back;
