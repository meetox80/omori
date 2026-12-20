attribute vec2 aPosition;
attribute vec2 aTexcoord;
attribute vec4 aColor;
uniform vec4 uTransform;
varying vec2 vTexcoord;
varying vec4 vColor;

void main()
{
    gl_Position = vec4(aPosition * uTransform.xy + uTransform.zw, 0.0, 1.0);
    vTexcoord = aTexcoord;
    vColor = aColor;
}
