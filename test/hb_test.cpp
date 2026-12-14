// Checks the oversampler on its own: a sine through up then down must come back unchanged
// below 17 kHz, and an image-band tone at the fast rate must come out of down() 69 dB down.
#include "../src/kraken.h"
#include <cstdio>
#include <cmath>
int main(){
  const float sr=44100;
  for(float hz:{100.f,1000.f,10000.f,16000.f}){
    kraken::Halfband u,d; int lag=-1;
    static float in[44100],out[44100];
    for(int i=0;i<44100;i++){ in[i]=(float)std::sin(2*M_PI*(double)hz*i/44100.0); float a,b; u.up(in[i],a,b); out[i]=d.down(a,b);}    
    double best=-1; for(int L=0;L<60;L++){double c=0;for(int i=2000;i<40000;i++)c+=in[i-L]*out[i]; if(c>best){best=c;lag=L;}}
    double e=0,s=0; for(int i=2000;i<40000;i++){double r=out[i]-in[i-lag]; e+=r*r; s+=in[i-lag]*in[i-lag];}
    std::printf("%6.0f Hz: lag %d samples, error %.1f dB\n",hz,lag,10*std::log10(e/s+1e-30));
  }
  // image rejection: feed the fast-rate tone at 30 kHz (above fs/2 of the slow rate) into down()
  kraken::Halfband d; double s=0,o=0;
  for(int i=0;i<44100;i++){ float a=(float)std::sin(2*M_PI*30000.0*(2*i)/(2*44100.0)), b=(float)std::sin(2*M_PI*30000.0*(2*i+1)/(2*44100.0)); float y=d.down(a,b); if(i>1000){o+=y*y;s+=0.5;} }
  std::printf("30 kHz into down(): %.1f dB\n",10*std::log10(o/s));
}
