// SPDX-License-Identifier: LGPL-3.0-or-later
#include "burst_detector.h"
#include <cmath>
#include <algorithm>
void BurstDetector::reset(){m_pending.clear();m_pre.clear();m_capture.clear();m_noise=0;m_peak=0;m_warmup=0;m_quiet=0;m_high=0;m_cooldown=0;}
RadioBurst BurstDetector::finish(){RadioBurst result{m_capture,m_peak,true};reset();return result;}
QVector<RadioBurst>BurstDetector::feed(const QByteArray&iq){
    // 2,048 complex samples = 1 ms at the receiver's 2.048 MS/s rate.
    constexpr int block=4096,preBytes=131072,maxBytes=8192000;
    QVector<RadioBurst>ready;m_pending.append(iq);int offset=0;
    while(m_pending.size()-offset>=block){
        auto data=m_pending.mid(offset,block);offset+=block;
        auto*raw=reinterpret_cast<const unsigned char*>(data.constData());
        double power=0;
        for(int i=0;i<block;i+=2){double a=raw[i]-127.5,b=raw[i+1]-127.5;power+=a*a+b*b;}
        power=std::max(0.01,power/(block/2));
        if(!m_warmup)m_noise=power;
        const bool strong=power>m_noise*4; // 6 dB broadband energy rise; not a modulation claim.
        if(m_warmup<250){m_noise=m_noise*0.98+power*0.02;++m_warmup;}
        else if(m_capture.isEmpty()){
            if(!strong)m_noise=m_noise*0.995+power*0.005;
            if(m_cooldown>0)--m_cooldown;
            m_high=strong?m_high+1:0;
            if(m_high>=2&&m_cooldown==0){m_capture=m_pre;m_quiet=0;m_peak=10*std::log10(power/m_noise);}
        }
        if(!m_capture.isEmpty()){
            m_capture.append(data);m_peak=std::max(m_peak,10*std::log10(power/m_noise));
            m_quiet=strong?0:m_quiet+1;
            if(m_quiet>=60||m_capture.size()>=maxBytes){
                ready.append({m_capture,m_peak,m_capture.size()>=maxBytes});m_capture.clear();m_high=0;m_cooldown=100;
            }
        }
        m_pre.append(data);if(m_pre.size()>preBytes)m_pre.remove(0,m_pre.size()-preBytes);
    }
    m_pending.remove(0,offset);return ready;
}
