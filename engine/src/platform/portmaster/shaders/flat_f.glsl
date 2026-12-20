varying vec2 vTexcoord;
varying vec4 vColor;
uniform sampler2D uTexture;

void main()
{
    vec4 c = vec4(vColor.rgb, vColor.a * texture2D(uTexture, vTexcoord).a);
#ifdef ALPHA_TEST
    if (c.a < 0.5 / 255.0) discard;
#endif
    gl_FragColor = c;
}
