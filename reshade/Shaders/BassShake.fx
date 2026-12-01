// BassShake: shakes the car windows, mirrors and screen edges while the radio
// mod's Car Audio emitters rattle. Needs RadioXRattle.addon64 for live data; use
// "Preview" to set it up without the add-on.

#include "ReShade.fxh"

// Filled in by the add-on.
uniform float4 RattleRear < source = "sr_rattle_rear"; >;  // trunk, plate, glass, dash
uniform float4 RattleSide < source = "sr_rattle_side"; >;  // doors L/R, mirrors L/R
uniform float4 RattleInfo < source = "sr_rattle_info"; >;  // exterior, bass Hz, live

uniform int FrameCount < source = "framecount"; >;
uniform float Timer < source = "timer"; >;

uniform float Strength <
    ui_type = "slider"; ui_min = 0.0; ui_max = 20.0;
    ui_label = "Shake distance (pixels at 1080p)";
> = 4.0;

uniform float Response <
    ui_type = "slider"; ui_min = 0.5; ui_max = 6.0;
    ui_label = "Response to the bass";
    ui_tooltip = "How far a given rattle level moves the picture.";
> = 2.5;

// Window areas as screen fractions. The chase camera keeps every car in the
// same place, and from inside the glass is the top and sides of the picture, so
// the defaults fit any car; fine-tune them per taste.
uniform float WindowStrength <
    ui_type = "slider"; ui_min = 0.0; ui_max = 3.0;
    ui_category = "Windows";
    ui_label = "Window shake";
> = 1.0;

uniform float4 ChaseWindow <
    ui_type = "slider"; ui_min = 0.0; ui_max = 1.0; ui_step = 0.001;
    ui_category = "Windows";
    ui_label = "Chase camera: the car's glass (x, y, width, height)";
> = float4(0.372, 0.575, 0.256, 0.215);

uniform float4 Windscreen <
    ui_type = "slider"; ui_min = 0.0; ui_max = 1.0; ui_step = 0.001;
    ui_category = "Windows";
    ui_label = "Inside: windscreen";
> = float4(0.230, 0.140, 0.540, 0.350);

uniform float4 LeftWindow <
    ui_type = "slider"; ui_min = 0.0; ui_max = 1.0; ui_step = 0.001;
    ui_category = "Windows";
    ui_label = "Inside: left window";
> = float4(0.000, 0.500, 0.140, 0.170);

uniform float4 RightWindow <
    ui_type = "slider"; ui_min = 0.0; ui_max = 1.0; ui_step = 0.001;
    ui_category = "Windows";
    ui_label = "Inside: right window";
> = float4(0.860, 0.250, 0.140, 0.400);

uniform float EdgeStrength <
    ui_type = "slider"; ui_min = 0.0; ui_max = 2.0;
    ui_label = "Screen edge shake";
    ui_tooltip = "The HUD near the edges moves too. Set to 0 to keep it still.";
> = 0.35;

uniform float EdgeWidth <
    ui_type = "slider"; ui_min = 0.01; ui_max = 0.25;
    ui_label = "Screen edge width";
> = 0.05;

uniform float4 MirrorLeftRect <
    ui_type = "slider"; ui_min = 0.0; ui_max = 1.0; ui_step = 0.001;
    ui_category = "Mirrors (x, y, width, height; width 0 = off)";
    ui_label = "Left mirror";
> = float4(0.0, 0.0, 0.0, 0.0);

uniform float4 MirrorRightRect <
    ui_type = "slider"; ui_min = 0.0; ui_max = 1.0; ui_step = 0.001;
    ui_category = "Mirrors (x, y, width, height; width 0 = off)";
    ui_label = "Right mirror";
> = float4(0.0, 0.0, 0.0, 0.0);

uniform float4 RearViewRect <
    ui_type = "slider"; ui_min = 0.0; ui_max = 1.0; ui_step = 0.001;
    ui_category = "Mirrors (x, y, width, height; width 0 = off)";
    ui_label = "Rear-view mirror";
> = float4(0.0, 0.0, 0.0, 0.0);

uniform bool ShowRects <
    ui_category = "Setup";
    ui_label = "Outline the window and mirror areas";
> = false;

uniform float Preview <
    ui_type = "slider"; ui_min = 0.0; ui_max = 1.0;
    ui_category = "Setup";
    ui_label = "Preview (shake everything)";
> = 0.0;

float Hash(float n)
{
    return frac(sin(n * 12.9898) * 43758.5453);
}

// A new direction every frame: bass rates are above what a display can show.
float2 Jitter(float seed)
{
    float f = float(FrameCount % 4096);
    return float2(Hash(f + seed), Hash(f + seed + 37.0)) * 2.0 - 1.0;
}

bool InRect(float2 uv, float4 r)
{
    return r.z > 0.0 && r.w > 0.0 && all(uv >= r.xy) && all(uv <= r.xy + r.zw);
}

// Moves the picture inside a mirror, fading out towards its border.
float2 MirrorOffset(float2 uv, float4 r, float amount, float seed, float2 pixels)
{
    if (!InRect(uv, r))
        return float2(0.0, 0.0);
    float2 local = (uv - r.xy) / r.zw;
    float2 border = min(local, 1.0 - local);
    float fade = saturate(min(border.x, border.y) * 8.0);
    float2 moved = clamp(uv + Jitter(seed) * pixels * amount, r.xy, r.xy + r.zw);
    return (moved - uv) * fade;
}

// A pane of glass buzzing in its frame: the whole pane trembles, with a slight
// slow flex, and the movement dies out towards the border so no edge tears.
// Returns the offset in xy and how strongly the pane moves in z.
float3 Pane(float2 uv, float4 r, float amount, float seed, float2 pixels, float soft)
{
    if (amount <= 0.0 || !InRect(uv, r))
        return float3(0.0, 0.0, 0.0);
    float2 local = (uv - r.xy) / r.zw;
    float2 border = min(local, 1.0 - local);
    float fade = smoothstep(0.0, soft, border.x) * smoothstep(0.0, soft, border.y);
    float flex = sin(local.x * 5.0 + local.y * 3.0 + Timer * 0.09 + seed);
    float2 buzz = Jitter(seed) * float2(0.45, 1.0) + float2(0.0, flex * 0.35);
    float strength = fade * amount * WindowStrength;
    return float3(buzz * pixels * strength, strength);
}

float Outline(float2 uv, float4 r)
{
    if (!InRect(uv, r))
        return 0.0;
    float2 d = min(uv - r.xy, r.xy + r.zw - uv) / BUFFER_PIXEL_SIZE;
    return min(d.x, d.y) < 2.0 ? 1.0 : 0.0;
}

float4 BassShakePS(float4 position : SV_Position, float2 uv : TEXCOORD) : SV_Target
{
    float4 rear = saturate(max(RattleRear * Response, Preview));
    float4 side = saturate(max(RattleSide * Response, Preview));
    bool interior = Preview > 0.0 || RattleInfo.x < 0.5;

    float2 pixels = BUFFER_PIXEL_SIZE * Strength * (BUFFER_HEIGHT / 1080.0);
    float2 offset = float2(0.0, 0.0);

    // Edges: each side follows the emitters nearest to it.
    float back = max(rear.x, rear.y);
    float left = saturate(1.0 - uv.x / EdgeWidth) * max(side.x, back * 0.5);
    float right = saturate(1.0 - (1.0 - uv.x) / EdgeWidth) * max(side.y, back * 0.5);
    float top = saturate(1.0 - uv.y / EdgeWidth) * max(rear.z, back * 0.5);
    float bottom = saturate(1.0 - (1.0 - uv.y) / EdgeWidth) * max(rear.w, rear.x);
    float edge = max(max(left, right), max(top, bottom));
    offset += Jitter(1.0) * pixels * edge * EdgeStrength;

    // Mirrors are only on screen from inside the car.
    if (interior)
    {
        offset += MirrorOffset(uv, MirrorLeftRect, side.z, 11.0, pixels);
        offset += MirrorOffset(uv, MirrorRightRect, side.w, 23.0, pixels);
        offset += MirrorOffset(uv, RearViewRect, max(rear.z, max(side.z, side.w)),
                               31.0, pixels);
    }

    // Windows answer to the glass and to whatever else the bass is shaking.
    float bass = max(rear.z, 0.85 * max(max(rear.x, rear.y), max(side.x, side.y)));
    float3 glass = float3(0.0, 0.0, 0.0);
    if (RattleInfo.x > 0.5 && Preview <= 0.0)
    {
        // The glass is often dark from behind, so the window frame moves with it.
        glass = Pane(uv, ChaseWindow, bass, 3.0, pixels * 1.6, 0.14);
    }
    else
    {
        glass += Pane(uv, Windscreen, bass, 5.0, pixels * 0.7, 0.30);
        glass += Pane(uv, LeftWindow, max(bass, side.x), 7.0, pixels, 0.30);
        glass += Pane(uv, RightWindow, max(bass, side.y), 9.0, pixels, 0.30);
    }
    offset += glass.xy;

    float4 color = tex2D(ReShade::BackBuffer, uv + offset);
    // A faint double image, the way a vibrating pane blurs what is seen in it.
    if (glass.z > 0.0)
    {
        float4 ghost = tex2D(ReShade::BackBuffer, uv - glass.xy);
        color.rgb = lerp(color.rgb, ghost.rgb, saturate(glass.z) * 0.30);
    }
    if (ShowRects)
    {
        float line_ = max(Outline(uv, MirrorLeftRect),
                          max(Outline(uv, MirrorRightRect), Outline(uv, RearViewRect)));
        line_ = max(line_, RattleInfo.x > 0.5
            ? Outline(uv, ChaseWindow)
            : max(Outline(uv, Windscreen),
                  max(Outline(uv, LeftWindow), Outline(uv, RightWindow))));
        color.rgb = lerp(color.rgb, float3(1.0, 0.2, 0.8), line_);
    }
    return color;
}

technique BassShake <
    ui_tooltip = "Shakes windows, mirrors and screen edges with the radio mod's bass rattle.";
>
{
    pass
    {
        VertexShader = PostProcessVS;
        PixelShader = BassShakePS;
    }
}
