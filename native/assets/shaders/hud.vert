// HUD, vertex stage: canvas units (720 tall, y down, origin top-left) to clip
// space (-1..1, y up). No camera: the HUD is flat on the screen.
#version 410 core

layout(location = 0) in vec2 aPosition;
layout(location = 1) in vec4 aColor;

uniform vec2 uCanvas; // canvas width and height

out vec4 vColor;

void main() {
    vec2 ndc = vec2(aPosition.x / uCanvas.x * 2.0 - 1.0, 1.0 - aPosition.y / uCanvas.y * 2.0);
    gl_Position = vec4(ndc, 0.0, 1.0);
    vColor = aColor;
}
