// White where the normal texture has a surface, black where it is cleared.
void MAIN()
{
    const vec3 normal = texture(NORMAL_ROUGHNESS_TEXTURE, INPUT_UV).rgb;
    FRAGCOLOR = dot(normal, normal) > 0.01 ? vec4(1.0) : vec4(0.0, 0.0, 0.0, 1.0);
}
