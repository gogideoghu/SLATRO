// Brass-lit paper in the same orientation as M_ReelFace. Reserve the chip gutter.
UV=float2(UV.y,1.-UV.x);
float2 p=(UV-.5)*float2(1.625,1.052)+float2(.446,.511);
float4 ink=Texture2DSample(Icon,IconSampler,saturate(p));
float a=Texture2DSample(Icon,IconSampler,saturate(p-float2(.007,.022))).a;
float2 q=abs(UV-.5)*2;
float3 paper=lerp(float3(.99,.844,.63),float3(.77,.586,.401),UV.y*.61);
paper*=1.-.37*pow(q.x,6.)-.15*pow(q.y,14.);
paper+=float3(.075,.071,.047)*(1.-smoothstep(.005,.20,abs(UV.y-.19)));
float3 printColor=ink.rgb*(1.02-.13*p.y);
float3 plate=lerp(paper*(1.-.32*a),printColor,ink.a);
plate*=1.-.58*smoothstep(.936,1.,q.x)-.22*smoothstep(.979,1.,q.y);
if(dot(Rim.rgb,Rim.rgb)>0.) plate=lerp(plate,Rim.rgb,smoothstep(.895,.942,max(q.x,q.y)));
return plate;
