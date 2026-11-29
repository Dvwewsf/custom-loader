// GhostFibers HLSL - Bioluminescent 3D Fiber Ribbons, Flowing Dust & Violet Aura
// Faithfully converted from WebGL GhostFibers to DirectX 11 HLSL

static const float kRibbonLength = 24.0;
static const float3 kGlowColor = float3(0.545, 0.361, 0.965);     // #8b5cf6 rich electric violet
static const float3 kSecondaryColor = float3(0.380, 0.160, 0.780); // deep ultraviolet
static const float3 kLineColor = float3(1.0, 0.88, 0.98);          // luminous core filament

float hash11(float n)
{
    return frac(sin(n * 91.3458) * 47453.5453);
}

float hash21(float2 p)
{
    p = frac(p * float2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return frac(p.x * p.y);
}

float3x3 makeOrient(float yaw, float pitch, float roll)
{
    float cy = cos(yaw);
    float sy = sin(yaw);
    float cp = cos(pitch);
    float sp = sin(pitch);
    float cr = cos(roll);
    float sr = sin(roll);

    float3x3 ry = float3x3(
        cy,  0.0, -sy,
        0.0, 1.0, 0.0,
        sy,  0.0, cy
    );

    float3x3 rx = float3x3(
        1.0, 0.0, 0.0,
        0.0, cp,  sp,
        0.0, -sp, cp
    );

    float3x3 rz = float3x3(
        cr,  sr,  0.0,
        -sr, cr,  0.0,
        0.0, 0.0, 1.0
    );

    return mul(rz, mul(rx, ry));
}

float3 ribbonCenterLocal(float s, float4 uPlace, float uTime, float uWaves)
{
    float t = uTime;
    float ph = uPlace.w;
    float x = s * kRibbonLength;
    float y = uWaves * (0.52 * sin(x * 0.43 + t * 0.31 + ph) + 0.26 * sin(x * 0.79 - t * 0.23 + 1.3 + ph * 0.7)) + uPlace.x + x * uPlace.z;
    float z = uWaves * 0.65 * sin(x * 0.33 + t * 0.19 + 0.7 + ph * 1.3) + uPlace.y;
    return float3(x, y, z);
}

float ribbonTwist(float s, float layer, float4 uPlace, float uTime, float uTwist, float uRoll, float uVolume)
{
    float x = s * kRibbonLength;
    return uTwist * 0.483 * x + uRoll + uPlace.w * 0.6 + layer * uVolume * 0.42 + 0.5 * sin(x * 0.26 + uTime * 0.27 + uPlace.w);
}

struct ProjectedRibbon
{
    float2 p0;
    float2 p1;
    float3 normal;
    float depth;
    float widthScreen;
    float facing;
};

ProjectedRibbon evaluateRibbonAt(float s, float ribbonIdx, float4 place, float time, float roll, float3x3 orient, float2 viewport)
{
    ProjectedRibbon res;
    float waves = 1.0;
    float twistVal = 1.2;
    float volume = 0.7;
    float width = 0.62;
    float scale = 0.95;
    float focal = 1.767;
    float eyeZ = 7.5;

    float3 c0 = ribbonCenterLocal(s, place, time, waves);
    float3 c1 = ribbonCenterLocal(s + 0.005, place, time, waves);
    float3 tangent = normalize(c1 - c0);
    float3 up = float3(0.0, 1.0, 0.0);
    float3 n0 = normalize(up - tangent * dot(up, tangent));
    float3 b0 = cross(tangent, n0);
    float th = ribbonTwist(s, ribbonIdx - 1.0, place, time, twistVal, roll, volume);
    float3 across = cos(th) * n0 + sin(th) * b0;
    float3 sheet = -sin(th) * n0 + cos(th) * b0;

    res.normal = mul(orient, sheet);
    float3 w0 = mul(orient, c0 * scale);
    float3 w1 = mul(orient, (c0 + across * width) * scale);

    float3 toEye = normalize(float3(0.0, 0.0, eyeZ) - w0);
    res.facing = abs(dot(normalize(res.normal), toEye));

    float z0 = max(eyeZ - w0.z, 0.1);
    float z1 = max(eyeZ - w1.z, 0.1);
    res.depth = z0;

    res.p0 = (w0.xy / z0) * focal;
    res.p1 = (w1.xy / z1) * focal;
    res.widthScreen = length(res.p1 - res.p0);

    return res;
}

float3 evaluateGhostFibers(float2 uv, float2 pixel, float2 stageSize,
                           float fieldTime, float fieldIntro, float fieldRoll, float fieldFlow,
                           float2 mousePos, float2 mouseVel, float mousePresence, float mouseRadius,
                           float4 ripples[4])
{
    float2 p = (uv - 0.5) * float2(stageSize.x / stageSize.y, 1.0) * 2.0;

    // Interactive mouse distortion & wake
    float2 mouseScreen = (mousePos / stageSize - 0.5) * float2(stageSize.x / stageSize.y, 1.0) * 2.0;
    float mouseDist = length(p - mouseScreen);
    float mousePush = mousePresence * 0.18 * exp(-mouseDist * mouseDist / 0.12);
    p += (p - mouseScreen) / max(mouseDist, 0.01) * mousePush;

    float mouseAura = exp(-mouseDist * mouseDist / 0.15) * mousePresence * 0.35;

    // Ripple effect on click
    [unroll]
    for (int r = 0; r < 4; ++r)
    {
        float4 rip = ripples[r];
        if (rip.w > 0.0)
        {
            float2 ripScreen = (rip.xy / stageSize - 0.5) * float2(stageSize.x / stageSize.y, 1.0) * 2.0;
            float rDist = length(p - ripScreen);
            float rPhase = (rDist - rip.z * 1.2) / 0.12;
            float rAmp = exp(-rPhase * rPhase) * rip.w * 0.25;
            mouseAura += rAmp;
        }
    }

    float3x3 orient = makeOrient(0.65 * 0.85, 0.12, 18.0 * (kPi / 180.0));

    static const float4 kPlacements[3] = {
        float4(0.0, 0.0, 0.0, 0.0),
        float4(1.9, -4.6, -0.08, 2.4),
        float4(-1.05, 2.0, 0.12, 4.1)
    };
    static const float kRibbonGain[3] = {1.0, 0.55, 0.50};
    static const float kRibbonTints[3] = {0.0, 0.75, 0.35};

    float3 accumColor = float3(0.0, 0.0, 0.0);

    // Render 3 ribbon layers
    [unroll]
    for (int ribbon = 0; ribbon < 3; ++ribbon)
    {
        float4 place = kPlacements[ribbon];
        float gain = kRibbonGain[ribbon];
        float tintShift = kRibbonTints[ribbon];

        // Find closest point s along ribbon
        float sEst = clamp(p.x * 0.30 - p.y * 0.10 + place.z * 0.5, -0.48, 0.48);

        float bestDist = 1e9;
        float bestS = sEst;
        ProjectedRibbon bestRibbon;

        [unroll]
        for (int step = -2; step <= 2; ++step)
        {
            float sTry = clamp(sEst + (float)step * 0.06, -0.49, 0.49);
            ProjectedRibbon rib = evaluateRibbonAt(sTry, (float)ribbon, place, fieldTime, fieldRoll, orient, stageSize);
            float d = length(p - rib.p0);
            if (d < bestDist)
            {
                bestDist = d;
                bestS = sTry;
                bestRibbon = rib;
            }
        }

        // Refine s with 1 Newton step
        float ds = 0.01;
        ProjectedRibbon ribF = evaluateRibbonAt(bestS + ds, (float)ribbon, place, fieldTime, fieldRoll, orient, stageSize);
        float2 tangentScreen = (ribF.p0 - bestRibbon.p0) / ds;
        float tLen = length(tangentScreen);
        if (tLen > 1e-4)
        {
            float sOffset = dot(p - bestRibbon.p0, tangentScreen) / (tLen * tLen);
            bestS = clamp(bestS + sOffset, -0.49, 0.49);
            bestRibbon = evaluateRibbonAt(bestS, (float)ribbon, place, fieldTime, fieldRoll, orient, stageSize);
        }

        // Coordinates across the ribbon
        float2 toPixel = p - bestRibbon.p0;
        float2 acrossScreen = bestRibbon.p1 - bestRibbon.p0;
        float wScreen = max(bestRibbon.widthScreen, 0.005);
        float v = dot(toPixel, acrossScreen) / (wScreen * wScreen);

        // Ribbon bounds and distance falloff
        float ribbonMask = smoothstep(1.3, 0.7, abs(v));
        float endFade = smoothstep(0.5, 0.35, abs(bestS));

        // Fibers (threads)
        float numThreads = 64.0;
        float threadCoord = v * numThreads;
        float threadLine = abs(frac(threadCoord) - 0.5) * 2.0;
        float fiberCore = smoothstep(0.6, 0.0, threadLine);
        float fiberGlow = exp(-threadLine * threadLine * 2.5);

        // Flowing light beads along the fibers
        float beadSeed = hash11(floor(threadCoord) * 1.731 + (float)ribbon * 17.0);
        float beadPos = frac(bestS * 140.0 + fieldFlow * 0.4 + beadSeed * 30.0) - 0.5;
        float bead = exp(-beadPos * beadPos * 24.0);
        float beadIntensity = 0.55 + 0.45 * bead;

        // Twinkle / sparkle
        float twinklePhase = hash11(floor(threadCoord) * 13.7 + (float)ribbon * 3.0);
        float twinkle = pow(max(sin(fieldTime * 3.0 + twinklePhase * 60.0), 0.0), 20.0) * 3.0;

        // Fold glow (when ribbon is edge-on to the eye)
        float fold = pow(1.0 - bestRibbon.facing, 5.0) * 5.5;

        // Volumetric aura around the ribbon
        float aura = exp(-v * v * 2.2) * (0.35 + 0.4 * fold);

        // Colors
        float3 fiberColor = lerp(kGlowColor, kSecondaryColor, saturate(tintShift + sin(bestS * kPi) * 0.4 + 0.4));
        float3 litFiber = lerp(fiberColor, kLineColor, saturate(fiberCore * 0.65 + fold * 0.5 + twinkle * 0.4));

        float fiberLight = (fiberCore * 0.85 + fiberGlow * 0.4) * beadIntensity * (1.0 + fold + twinkle);
        float3 color = (litFiber * fiberLight + fiberColor * aura * 0.6) * ribbonMask * endFade * gain;

        accumColor += color;
    }

    // Ambient floating dust motes
    float dust = 0.0;
    [unroll]
    for (int d = 0; d < 8; ++d)
    {
        float id = (float)d;
        float2 dustPos = float2(
            sin(fieldTime * 0.18 + id * 1.47) * 1.4,
            cos(fieldTime * 0.14 + id * 2.13) * 0.8
        );
        float dDist = length(p - dustPos);
        float dTwinkle = pow(max(sin(fieldTime * 1.5 + id * 17.1), 0.0), 8.0);
        dust += exp(-dDist * dDist * 180.0) * (0.4 + 0.6 * dTwinkle) * 0.8;
    }
    accumColor += (kGlowColor * 0.5 + kLineColor * 0.5) * dust;

    // Mouse interactive aura
    accumColor += kGlowColor * mouseAura;

    // Tone map & subtle glow
    accumColor = 1.0 - exp(-accumColor * 1.35);

    return accumColor;
}
