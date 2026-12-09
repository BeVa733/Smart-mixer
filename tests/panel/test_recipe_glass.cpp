#include <RecipeGlass.h>
#include <iostream>
#include <cstdlib>
using namespace smart_mixer;
#define CHECK(x) do { if(!(x)) { std::cerr<<__LINE__<<": "<<#x<<'\n';std::exit(1); } } while(false)
int main() {
  std::vector<Ingredient> items;
  for(unsigned i=0;i<3;++i) { Ingredient item;item.id=i+1;item.color=0xFF0000>>(8*i);items.push_back(item); }
  Recipe r;r.ml1=10;r.ml2=20;r.ml3=30;for(unsigned i=0;i<3;++i) r.ingredientIds[i]=i+1;
  const unsigned orders[6][3]={{1,2,3},{1,3,2},{2,1,3},{2,3,1},{3,1,2},{3,2,1}};
  const unsigned volumes[]={10,20,30};
  for(unsigned o=0;o<6;++o) for(unsigned mask=1;mask<8;++mask) {
    Recipe input=r;input.firstPump=o/2+1;input.reverseOrder=o%2;
    input.ml1=(mask&1) ? 10 : 0;input.ml2=(mask&2) ? 20 : 0;input.ml3=(mask&4) ? 30 : 0;
    auto glass=recipeGlass(input,items);unsigned at=0,total=0;
    for(unsigned slot:orders[o]) if(mask&(1<<(slot-1))) { CHECK(glass.layers[at].color==items[slot-1].color);CHECK(glass.layers[at].ml==volumes[slot-1]);total+=volumes[slot-1];++at; }
    CHECK(glass.count==at&&glass.total==total);
  }
  r.layered=false;auto mixed=recipeGlass(r,items);CHECK(mixed.count==1&&mixed.layers[0].ml==60&&mixed.layers[0].color==0x2B5580);
  items[0].color=items[1].color=items[2].color=0xFFAA22;mixed=recipeGlass(r,items);CHECK(mixed.layers[0].color==0xFFAA22);
  r.ml1=r.ml2=r.ml3=1000;CHECK(recipeGlass(r,items).total==3000);
  r.ingredientIds[0]=99;CHECK(!recipeGlass(r,items).count);
  r.ml1=r.ml2=r.ml3=0;CHECK(!recipeGlass(r,items).count);
  std::cout<<"Recipe illustrations: six orders, empty components, proportions and mixed colour passed\n";
}
