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
// Etched bus lines and paired vias in the outer margins. Lock the board to
// the cabinet while the existing periodic lighting moves across it.
float2 cell = frac(UV*float2(12.,6.75));
float ramp = clamp(cell.x-.32,0.,.25);
float route = abs(abs(cell.y-.30-ramp)-.055);
float2 pad = float2(cell.x-.72,route);
float via = 1.-smoothstep(.006,.014,abs(length(pad)-.026));
float trace = (1.-smoothstep(.003,.011,route))*(1.-smoothstep(.715,.721,cell.x))*
              smoothstep(.06,.08,cell.x);
float edge = smoothstep(.28,.5,max(abs(r.x),abs(r.y)));
return c + (ColorB.rgb + float3(.018,.027,.032))*edge*(.13+.15*f)*max(trace,via);
