varying vec2 vTexcoord;
uniform sampler2D uTexture;
uniform vec4 uSize;
uniform vec4 uParam;

void main()
{
    vec2 texel = vTexcoord * uSize.xy;
    vec2 base = floor(texel);
    vec2 d = texel - base - 0.5;
    vec2 f = (d - clamp(d, -uParam.y, uParam.y)) * uParam.x + 0.5;
    gl_FragColor = vec4(texture2D(uTexture, (base + f) * uSize.zw).rgb, 1.0);
}
