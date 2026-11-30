Texture2D Source : register(t0);
SamplerState SourceSampler : register(s0);

struct VSOut
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};

VSOut VS(uint id : SV_VertexID)
{
    VSOut output;
    output.uv = float2((id << 1) & 2, id & 2);
    output.position = float4(output.uv * float2(2, -2) + float2(-1, 1), 0, 1);
    return output;
}

float4 PS(VSOut input) : SV_Target
{
    return Source.SampleLevel(SourceSampler, input.uv, 0);
}
