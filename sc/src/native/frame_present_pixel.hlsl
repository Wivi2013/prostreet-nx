struct Push { uint64_t vertex; uint64_t pixel; uint64_t shared_bank; };
[[vk::push_constant]] ConstantBuffer<Push> constants;
Texture2D<float4> textures[]:register(t0,space0);
SamplerState samplers[]:register(s0,space3);
float4 main([[vk::location(0)]] float2 uv:TEXCOORD0):SV_Target0 {
  float2 scale=vk::RawBufferLoad<float2>(constants.shared_bank);
  float3 color=saturate(textures[0].Sample(samplers[0],uv*scale).rgb);
  float3 index=color*255;
  uint3 lo=(uint3)index;uint3 hi=min(lo+1,255);
  float3 lower=float3(vk::RawBufferLoad<float4>(constants.pixel+lo.r*16).r,
      vk::RawBufferLoad<float4>(constants.pixel+lo.g*16).g,vk::RawBufferLoad<float4>(constants.pixel+lo.b*16).b);
  float3 upper=float3(vk::RawBufferLoad<float4>(constants.pixel+hi.r*16).r,
      vk::RawBufferLoad<float4>(constants.pixel+hi.g*16).g,vk::RawBufferLoad<float4>(constants.pixel+hi.b*16).b);
  return float4(lerp(lower,upper,frac(index)),1);
}
