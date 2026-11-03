// =====================================================================================================
//  render/shader_sources.h - GLSL source of the world renderer
// =====================================================================================================
//  Programs (vertex + fragment):
//    world            kWorldVertex          + kLitFragment     static and dynamic models
//    character        kCharacterVertex      + kLitFragment     morphs between two key frames
//    shadow           kShadowVertex         + kShadowFragment  depth only, from the sun
//    characterShadow  kCharacterShadowVertex+ kShadowFragment
//
//  Vertex attributes: 0 position, 1 normal, 2 uv; characters add 3 position B, 4 normal B
//  (position A/B = the two key frames around the current time, mixed by uLerp).
// =====================================================================================================
#pragma once

namespace reborn::shaders {

extern const char* const kWorldVertex;
extern const char* const kCharacterVertex;
extern const char* const kLitFragment;
extern const char* const kShadowVertex;
extern const char* const kCharacterShadowVertex;
extern const char* const kShadowFragment;
extern const char* const kSpriteVertex;     // sprites: tracers, sparks (SpriteDraw), additive
extern const char* const kSpriteFragment;

}  // namespace reborn::shaders
