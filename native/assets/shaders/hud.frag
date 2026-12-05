// HUD, fragment stage: the color as given. HUD colors are display colors
// (picked by eye, like CSS), so there's no lighting and no gamma step.
#version 410 core

in vec4 vColor;
out vec4 fragColor;

void main() {
    fragColor = vColor;
}
