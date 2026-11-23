#include <kimia/World.h>
#include <kimia/InputRouter.h>
#include <kimia/NetSession.h>
#include <iostream>
int main(){
 kimia::WorldEditor w;std::string error;
 if(!w.startPublished("Worlds/kooche_abuzar.kimia",error)){std::cerr<<error;return 1;}
 w.drainEvents();
 kimia::Rule rule;rule.name="count whistle";rule.trigger=kimia::Trigger::Event;rule.subject="whistle";
 kimia::Action action;action.act=kimia::Act::AddVariable;action.text="audit-count";action.number=1;
 rule.actions.push_back(action);w.addRule(rule);
 w.resetBall();
 w.update(1.0/60);auto first=w.world().logic.numberOf("audit-count");
 w.update(1.0/60);auto second=w.world().logic.numberOf("audit-count");
 std::cout<<"undrained one whistle: first="<<first<<" second="<<second<<"\n";
 std::cout<<"queued events="<<w.drainEvents().size()<<"\n";
 w.setNetSeat(1);w.setBallPosition({2,1,2});auto before=w.ballPosition();
 kimia::InputState input;input.tap(kimia::Key::R);kimia::routeEditorInput(w,input,1.0/60);auto after=w.ballPosition();
 std::cout<<"online R before="<<before.x<<","<<before.y<<","<<before.z<<" after="<<after.x<<","<<after.y<<","<<after.z<<" (no ledger frame applied)\n";
}
