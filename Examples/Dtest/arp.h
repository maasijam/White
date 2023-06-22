#ifndef ARP_H_
#define ARP_H_

class Arp {
 public:
  Arp() { }
  ~Arp() { }
  void Init();
  void Trig();
  bool isTrig = false;
};

#endif  // ARP_H_