// White where the depth texture has a surface, black where it is cleared.
void MAIN()
{
    FRAGCOLOR = texture(DEPTH_TEXTURE, INPUT_UV).r < 1.0 ? vec4(1.0) : vec4(0.0, 0.0, 0.0, 1.0);
}
