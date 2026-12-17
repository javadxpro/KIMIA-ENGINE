#include <kimia/BoxCollision.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <random>
#include <vector>
using namespace kimia;
// Independent reference: break the line into intervals where the closest box
// feature is fixed; squared distance to that feature is a quadratic.
long double reference(const Vec3&p,const Vec3&v,const Vec3&h,long double r){
 long double x[3]={p.x,p.y,p.z},d[3]={v.x,v.y,v.z},half[3]={h.x,h.y,h.z};std::vector<long double> cuts{0,1};
 for(int i=0;i<3;i++) if(d[i]!=0)for(int sign:{-1,1}){long double t=(sign*half[i]-x[i])/d[i];if(t>0&&t<1)cuts.push_back(t);}
 std::sort(cuts.begin(),cuts.end());
 for(size_t j=1;j<cuts.size();j++){long double lo=cuts[j-1],hi=cuts[j],mid=(lo+hi)/2,a=0,b=0,c=-r*r;
  for(int i=0;i<3;i++){long double z=x[i]+d[i]*mid,bound=z < -half[i]?-half[i]:z>half[i]?half[i]:z;if(z>=-half[i]&&z<=half[i])continue;long double q=x[i]-bound;a+=d[i]*d[i];b+=2*q*d[i];c+=q*q;}
  auto f=[&](long double t){return (a*t+b)*t+c;};if(f(lo)<=0)return lo;
  if(a>0){long double disc=b*b-4*a*c;if(disc>=0){long double root=(-b-std::sqrt(disc))/(2*a);if(root>=lo&&root<=hi)return root;}}
 }
 return 2;
}
int main(){std::mt19937_64 rng(284971);std::uniform_real_distribution<double> u(-1,1),v(0,1),logs(-10,2);int hits=0,miss=0,ind=0,invalid=0,bad=0,truthHit=0;double maxEarly=0;
 for(int k=0;k<40000;k++){double scale=std::pow(10.,logs(rng));Vec3 p{u(rng)*4*scale,u(rng)*4*scale,u(rng)*4*scale},d{u(rng)*6*scale,u(rng)*6*scale,u(rng)*6*scale},h{(.2+v(rng))*scale,(.2+v(rng))*scale,(.2+v(rng))*scale};double r=(.1+v(rng))*scale;
  long double truth=reference(p,d,h,r);if(truth<=1)truthHit++;SphereAabbHit hit;hit.time=42;auto status=sweepSphereAabb(p,r,d,{},h,{},hit);
  bool err=false;if(status==MeshSweepStatus::Hit){hits++;if(truth<=1&&hit.time>truth+1e-9)err=true;Vec3 q=p+d*hit.time;double dx=std::max(0.,std::abs(q.x)-h.x),dy=std::max(0.,std::abs(q.y)-h.y),dz=std::max(0.,std::abs(q.z)-h.z);double gap=std::hypot(dx,dy,dz)-r;maxEarly=std::max(maxEarly,gap/r);if(gap>std::min(1e-7,r*1e-6)*1.0001+scale*1e-13)err=true;}
  else if(status==MeshSweepStatus::Miss){miss++;if(truth<=1)err=true;if(hit.time!=42)err=true;}else if(status==MeshSweepStatus::Indeterminate){ind++;if(hit.time!=42)err=true;}else {invalid++;err=true;}
  if(err){if(bad<5)std::printf("failure k=%d status=%d truth=%.15Lg time=%.15g scale=%.9g\n",k,int(status),truth,hit.time,scale);bad++;}
 }
 std::printf("seed=284971 cases=40000 reference_hits=%d hit=%d miss=%d indeterminate=%d invalid=%d failures=%d max_positive_gap_over_radius=%.9g\n",truthHit,hits,miss,ind,invalid,bad,maxEarly);return bad?1:0;}
