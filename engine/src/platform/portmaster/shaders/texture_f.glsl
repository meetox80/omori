varying vec2 vTexcoord;
varying vec4 vColor;
uniform sampler2D uTexture;

void main()
{
    vec4 c = texture2D(uTexture, vTexcoord) * vColor;
#ifdef ALPHA_TEST
    if (c.a < 0.5 / 255.0) discard;
#endif
    gl_FragColor = c;
}
