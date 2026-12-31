R"MSL(
struct LyricQuad {
  float4 rect;
  float4 normal;
  float4 highlight;
  float4 effect;
};
struct LyricVertex {
  float4 position [[position]];
  float2 uv;
  float y;
};
vertex LyricVertex lyricVertex(uint i [[vertex_id]], constant LyricQuad &q [[buffer(0)]]) {
  float2 uv = float2(i & 1, i >> 1);
  float2 p = q.rect.xy + q.rect.zw * uv;
  return {float4(p.x*2-1,1-p.y*2,0,1),uv,p.y};
}
// 字形纵向有两倍采样。上下两个半像素各做三次 B 样条插值再取平均，
// 五行权重为 (a, a+b, b+c, c+d, d)/2，借助线性采样合并为三次读取。
float lyricCoverage(texture2d<float> mask, float2 uv) {
  if (mask.get_height() == 1) return 1; // 背景和拖动指示线
  float h = float(mask.get_height());
  float t = fract(uv.y*h), u = 1-t;
  float a = u*u*u/6, d = t*t*t/6;
  float b = (4-6*t*t+3*t*t*t)/6;
  float c = (4-6*u*u+3*u*u*u)/6;
  float top = 2*a+b, bottom = c+2*d;
  float2 mid = uv + float2(0,(.5f-t)/h);
  float2 dy = float2(0,1/h);
  return .5f * (top * mask.sample(linearTex,mid-dy*(1+a/top)).r +
                (b+c) * mask.sample(linearTex,mid).r +
                bottom * mask.sample(linearTex,mid+dy*(1+d/bottom)).r);
}
fragment float4 lyricFragment(LyricVertex v [[stage_in]], constant LyricQuad &q [[buffer(0)]],
                              texture2d<float> mask [[texture(0)]]) {
  float coverage = lyricCoverage(mask,v.uv);
  float fade = q.effect.y;
  if (fade > 0) coverage *= saturate(min(v.y,1-v.y)/fade);
  float4 color = v.uv.x < q.effect.x ? q.highlight : q.normal;
  float alpha = coverage * color.a;
  return float4(color.rgb * alpha,alpha);
}
)MSL"
