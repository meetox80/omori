varying vec2 vTexcoord;
uniform sampler2D uTexture;
uniform vec4 uParam;

void main()
{
    vec3 c = texture2D(uTexture, vTexcoord).rgb;
    float g = (c.r + c.g + c.b) / 3.0;
    gl_FragColor = vec4(mix(c, vec3(g), uParam.x), 1.0);
}
