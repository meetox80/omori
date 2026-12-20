varying vec4 vColor;

void main()
{
#ifdef ALPHA_TEST
    if (vColor.a < 0.5 / 255.0) discard;
#endif
    gl_FragColor = vColor;
}
