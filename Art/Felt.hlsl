// Slow circulating enamel bands. FlowPhase is a UI clock in cycles, paused in reduced motion.
float t = 6.28318530718 * FlowPhase;
float2 orbit = float2(cos(t),sin(t));
float2 p = (UV-.5)*float2(5.9,3.7);
float2 a = p + .22*orbit;
float d = sin(1.7*a.y + .56*cos(1.25*a.x)) + .5*cos(1.85*a.x-.65*orbit.y);
float b = 1.32*a.x + d + .6*sin(.95*p.y+orbit.x);
float f = sin(b + .42*sin(2.1*a.y+orbit.y))*.5+.5;
float band = .5+.5*cos(14.0*b+1.9*sin(a.y*3.0));
float dye = saturate(.18+.55*f+.13*smoothstep(.6,.88,band)+.08*d);
float3 c = lerp(ColorA.rgb,ColorB.rgb,dye);
float2 r = UV-.5;
c = lerp(c,ColorC.rgb,.53*smoothstep(.22,.51,dot(r,r)));
return c;
