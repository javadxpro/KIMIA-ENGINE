#include <kimia/MeshMassProperties.h>
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <random>
static double component(const kimia::Vec3& v,int i) {return i==0?v.x:(i==1?v.y:v.z);}
int main(){
 std::mt19937_64 gen(712381);std::uniform_real_distribution<double> u(-2,2), m(.1,8), sc(.3,2);
 int tested=0,failed=0,rejected=0; double maxCenter=0,maxTensor=0;
 for(int iter=0;iter<6000;iter++) {
  std::vector<kimia::Vec3> v{{u(gen),u(gen),u(gen)},{u(gen),u(gen),u(gen)},{u(gen),u(gen),u(gen)}};
  kimia::Vec3 scale{sc(gen)*(iter%2?-1:1),sc(gen),sc(gen)}; double mass=m(gen);
  kimia::MeshShellMassProperties p;
  if(!kimia::calculateMeshShellMass(v,{0,1,2},scale,mass,p)){rejected++;continue;}
  kimia::Vec3 a{v[0].x*scale.x,v[0].y*scale.y,v[0].z*scale.z};
  kimia::Vec3 b{v[1].x*scale.x,v[1].y*scale.y,v[1].z*scale.z};
  kimia::Vec3 c{v[2].x*scale.x,v[2].y*scale.y,v[2].z*scale.z};
  kimia::Vec3 center=(a+b+c)/3.0, da=a-center,db=b-center,dc=c-center;
  double cov[3][3];for(int i=0;i<3;i++)for(int j=0;j<3;j++) cov[i][j]=(component(da,i)*component(da,j)+component(db,i)*component(db,j)+component(dc,i)*component(dc,j))/12.0;
  double trace=cov[0][0]+cov[1][1]+cov[2][2];
  kimia::Vec3 axis[3]={p.principalToModel.rotate({1,0,0}),p.principalToModel.rotate({0,1,0}),p.principalToModel.rotate({0,0,1})};
  double err=0,den=0; for(int i=0;i<3;i++)for(int j=0;j<3;j++){
    double expected=mass*((i==j?trace:0)-cov[i][j]), actual=0;
    for(int k=0;k<3;k++)actual+=component(axis[k],i)*component(p.principalInertia,k)*component(axis[k],j);
    err=std::max(err,std::abs(actual-expected));den=std::max(den,std::abs(expected));
  }
  double cerr=std::hypot(center.x-p.center.x,center.y-p.center.y,center.z-p.center.z);
  double rel=err/std::max(den,1e-300); maxCenter=std::max(maxCenter,cerr);maxTensor=std::max(maxTensor,rel);
  if(cerr>1e-12||rel>1e-11||!std::isfinite(rel)) {failed++; if(failed<4)std::cout<<"fail iter="<<iter<<" err="<<rel<<"\n";} tested++;
 }
 std::cout<<std::setprecision(8)<<"seed=712381 tested="<<tested<<" rejected="<<rejected<<" failed="<<failed<<" max_center_abs="<<maxCenter<<" max_tensor_relative="<<maxTensor<<"\n";return failed?1:0;
}
