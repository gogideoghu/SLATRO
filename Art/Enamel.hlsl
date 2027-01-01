// Object-locked fine powder coat, specified in centimetres.
float2 p=floor(UV*10.);
float3 q=frac(p.xyx*float3(.1031,.1030,.0973));
q+=dot(q,q.yzx+33.33);
float grain=frac((q.x+q.y)*q.z)-.5;
return pow(saturate(Pigment.rgb+grain*.021),2.2);
