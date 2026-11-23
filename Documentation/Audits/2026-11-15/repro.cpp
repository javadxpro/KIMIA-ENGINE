#include <kimia/Scene.h>
#include <kimia/Time.h>
#include <kimia/RuntimeLoop.h>
#include <kimia/NetSession.h>
#include <kimia/KngRuntime.h>
#include <fstream>
#include <iostream>
#include <limits>
int main() {
  using namespace kimia;
  Scene s; EntityData e; e.name="duplicate";
  s.restore(9,e); s.restore(2,e);
  std::cout<<"scene duplicate restored 9 then 2: find="<<s.find("duplicate")<<" (expected 2)\n";
  Scene w; auto a=w.create("old"); w.restore(std::numeric_limits<u32>::max(),e);
  auto b=w.create("new");
  std::cout<<"scene wrap: old="<<a<<" new="<<b<<" stored name="<<w.get(b)->name<<"\n";
  try { FixedTimeStep f(std::numeric_limits<double>::quiet_NaN());
    std::cout<<"FixedTimeStep(NaN) accepted, steps="<<f.advance(1.0,[](double){})<<"\n";
  } catch(...) { std::cout<<"FixedTimeStep NaN rejected\n"; }
  RuntimeLoop r; auto steps=r.tick(.25,[](double){});
  std::cout<<"runtime .25 sec at 60Hz: executed="<<steps<<" droppedSteps="<<r.stats().droppedSteps<<"\n";
  net::PlayerInput input; const u8 bytes[]={128,128,0};
  net::decodeInput(bytes,3,input);
  std::cout<<"decoded hostile axis="<<input.moveX<<" (expected >= -1)\n";
  kng::runtime::ExtractOptions x; x.package="build/kng-smoke.kng"; x.dest="build/audit-2026-11-15/extracted";
  x.skipSameSize=false; std::vector<std::string> written; usize skipped; std::string error;
  if(!kng::runtime::extract(x,written,skipped,error)) {std::cerr<<error;return 1;}
  kng::Package p; kng::Layout l; kng::readHeader(x.package,p,l,error);
  auto path=x.dest/p.entries.front().path;
  {std::fstream f(path,std::ios::in|std::ios::out|std::ios::binary); char c;f.get(c);f.seekp(0);f.put(static_cast<char>(c^1));}
  x.skipSameSize=true;
  if(!kng::runtime::extract(x,written,skipped,error)){std::cerr<<error;return 1;}
  std::vector<u8> expected; kng::readEntry(x.package,l,p.entries.front(),expected,error);
  char actual;{std::ifstream f(path,std::ios::binary);f.get(actual);}
  std::cout<<"KNG altered same-size entry survives extraction="<<(static_cast<u8>(actual)!=expected[0])<<" skipped="<<skipped<<"\n";
  kng::runtime::RunOptions run;run.package=x.package;run.workDir=x.dest;run.dryRun=true;kng::runtime::RunResult result;
  bool ok=kng::runtime::run(run,result,error);
  std::cout<<"KNG run(dryRun) accepts altered extracted cache="<<ok<<"\n";
}
