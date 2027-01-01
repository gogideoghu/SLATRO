// Worn two-tone stove enamel. UVs are local centimetres so scratches stay
// attached to a moving part. Broad facets carry the warm work-lamp shading.
float2 p=floor(UV*6.);
float3 a=frac(p.xyx*float3(.1031,.1030,.0973));
a+=dot(a,a.yzx+33.33);
float grain=frac((a.x+a.y)*a.z);
float3 b=frac(floor(p.xyx/float3(12.,3.,12.))*float3(.171,.157,.131));
b+=dot(b,b.yzx+31.71);
float chips=frac((b.x+b.y)*b.z);
// Sparse rub marks at the edge of a casting. Quiet centre for type.
float edgeWear=1.-smoothstep(.0,.48,min(abs(UV.x),abs(UV.y)));
float scratch=step(.965,chips)*step(.80,grain)*edgeWear;
float3 paint=Pigment.rgb*Tint.rgb;
float exposure=1.+(grain-.5)*.038+(chips-.5)*.016;
paint=lerp(paint*exposure,float3(.56,.43,.32),scratch*.24);
// Key above the right side of the hood and lower amber bounce off the desk.
float2 uv=GetViewportUV(Parameters);
float2 axis=(uv-float2(.48,.46))*float2(1.37,1.);
float key=saturate(1.-dot(axis,axis)*2.);
float rim=smoothstep(.33,.51,abs(uv.x-.5));
float3 light=lerp(float3(.72,.77,.83),float3(1.12,1.077,.975),key);
light+=float3(.24,.093,.016)*smoothstep(.58,.95,uv.y);
light*=1.-.19*rim;
return pow(saturate(paint*light),2.2);
