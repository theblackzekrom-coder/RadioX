// Minimal stand-in for ReShade's ReShade.fxh, written for the compile test of
// BassShake.fx only. It declares just what that shader uses. Not shipped.

#pragma once

#define BUFFER_PIXEL_SIZE float2(1.0 / BUFFER_WIDTH, 1.0 / BUFFER_HEIGHT)

namespace ReShade
{
    texture BackBufferTex : COLOR;
    sampler BackBuffer { Texture = BackBufferTex; };
}

void PostProcessVS(in uint id : SV_VertexID, out float4 position : SV_Position,
                   out float2 texcoord : TEXCOORD)
{
    texcoord.x = (id == 2) ? 2.0 : 0.0;
    texcoord.y = (id == 1) ? 2.0 : 0.0;
    position = float4(texcoord * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
}
