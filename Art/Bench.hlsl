// Worn two-tone stove enamel. UVs are local centimetres so scratches stay
// attached to a moving part. Broad facets carry the warm work-lamp shading.
float2 p=floor(UV*6.);
float3 a=frac(p.xyx*float3(.1031,.1030,.0973));
a+=dot(a,a.yzx+33.33);
float grain=frac((a.x+a.y)*a.z);
float3 b=frac(floor(p.xyx/float3(12.,3.,12.))*float3(.171,.157,.131));
b+=dot(b,b.yzx+31.71);
float chips=frac((b.x+b.y)*b.z);
float scratch=step(.98,chips)*step(.72,grain);
float3 paint=Pigment.rgb*Tint.rgb;
float exposure=1.+(grain-.5)*.113+(chips-.5)*.052;
paint=lerp(paint*exposure,float3(.56,.43,.32),scratch*.34);
// Key above the right side of the hood and lower amber bounce off the desk.
float2 uv=GetViewportUV(Parameters);
float2 axis=(uv-float2(.61,.34))*float2(1.37,1.);
float key=saturate(1.-dot(axis,axis)*2.);
float rim=smoothstep(.33,.51,abs(uv.x-.5));
float3 light=lerp(float3(.76,.80,.88),float3(1.08,1.055,.985),key);
light+=float3(.24,.093,.016)*smoothstep(.58,.95,uv.y);
light*=1.-.19*rim;
return pow(saturate(paint*light),2.2);
