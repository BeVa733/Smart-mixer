#pragma once
#include "Recipe.h"

namespace smart_mixer {
struct GlassLayer { uint32_t color=0;uint16_t ml=0; };
struct RecipeGlass { GlassLayer layers[3];unsigned count=0;uint16_t total=0; };
// Bottom-to-top order follows the logical recipe, independently of pump wiring.
// Mixed drinks use a volume-weighted RGB illustration, not a physical colour model.
inline RecipeGlass recipeGlass(const Recipe &r,const std::vector<Ingredient> &items) {
  RecipeGlass glass;const uint16_t ml[]={r.ml1,r.ml2,r.ml3};uint32_t colors[3]={};
  for(unsigned i=0;i<3;++i) if(ml[i]) {
    bool found=false;for(const auto &item:items) if(item.id==r.ingredientIds[i]&&item.id) { colors[i]=item.color;found=true;break; }
    if(!found) return glass;
  }
  unsigned order[3]={r.firstPump,0,0},at=1;
  if(r.firstPump<1||r.firstPump>3) return glass;
  for(unsigned i=1;i<=3;++i) if(i!=r.firstPump) order[at++]=i;
  if(r.reverseOrder) { unsigned i=order[1];order[1]=order[2];order[2]=i; }
  for(unsigned slot:order) if(ml[slot-1]) {
    auto &layer=glass.layers[glass.count++];layer.color=colors[slot-1];layer.ml=ml[slot-1];glass.total+=layer.ml;
  }
  if(!r.layered&&glass.total) {
    uint32_t rgb[3]={};
    for(unsigned i=0;i<glass.count;++i) for(unsigned c=0;c<3;++c) rgb[c]+=((glass.layers[i].color>>(16-c*8))&255)*glass.layers[i].ml;
    glass.count=1;glass.layers[0].ml=glass.total;glass.layers[0].color=0;
    for(unsigned c=0;c<3;++c) glass.layers[0].color|=((rgb[c]+glass.total/2)/glass.total)<<(16-c*8);
  }
  return glass;
}
}
