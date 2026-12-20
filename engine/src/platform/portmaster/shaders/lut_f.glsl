varying vec2 vTexcoord;
uniform sampler2D uTexture;
uniform sampler2D uLut;
uniform vec4 uParam;

void main()
{
    float i = dot(texture2D(uTexture, vTexcoord), uParam);
    vec4 c = texture2D(uLut, vec2(i * (255.0 / 256.0) + 0.5 / 256.0, 0.5));
#ifdef ALPHA_TEST
    if (c.a < 0.5 / 255.0) discard;
#endif
    gl_FragColor = c;
}
