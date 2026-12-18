attribute vec2 p;
attribute vec3 c;
uniform float angle;
uniform float aspect;
varying vec3 v;
void main() {
  float s = sin(angle), k = cos(angle);
  gl_Position = vec4((p.x * k - p.y * s) / aspect, p.x * s + p.y * k, 0.0, 1.0);
  v = c;
}
