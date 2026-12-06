// Dead Space 2 United by Richard Hafer.
#include "../src/coop_grab_transition.h"
using namespace grab_transition;
static_assert(Next(true,false,true,false,false,true)==Action::Finish);
static_assert(Next(false,false,true,false,false,true)==Action::Wait);
static_assert(PreferJoint(true,0.6f,false,0.1f));
static_assert(!PreferJoint(false,0.1f,true,0.6f));
static_assert(PreferJoint(true,0.2f,true,0.6f));
static_assert(!PreferJoint(true,3.0f,false,0.1f));
static_assert(PreferJoint(false,0.1f,false,0.6f));
static_assert(BlockFire(true,true,false));
static_assert(BlockFire(true,false,true));
static_assert(!BlockFire(false,false,true));
static_assert(!BlockFire(true,false,false));
static_assert(Next(false,false,false,true,false)==Action::Cancel);
static_assert(Next(true,false,false,true,false)==Action::Kill);
static_assert(Next(false,true,true,true,false)==Action::Cancel);
static_assert(Next(true,false,true,false,false)==Action::Wait);
static_assert(Next(false,false,true,false,false)==Action::Wait);
static_assert(Next(false,false,true,true,false)==Action::Retry);
static_assert(Next(false,false,true,true,true)==Action::Cancel);
static_assert(Next(true,false,true,true,true)==Action::Finish);
int main(){}
