"""Run ownership.cpp on macOS with in-memory NVS, simulated time and CommonCrypto."""
import pathlib
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]

PLATFORM = r'''
#pragma once
#include <string>
#include <map>
#include <cassert>
#include <cstring>
#include <cstdlib>
#include <CommonCrypto/CommonHMAC.h>
#include <CommonCrypto/CommonDigest.h>
struct String:std::string {
  using std::string::string;
  String(std::string s): std::string(s) {}
  bool isEmpty()const{return empty();}
  String substring(int a,int b)const{return substr(a,b-a);}
};
uint32_t nowMs=1;
uint32_t millis(){return nowMs;}
void esp_fill_random(void *p,size_t n){static int i=0;memset(p,++i,n);}
std::map<String,String> nvs;
struct Preferences {
  bool begin(const char*,bool){return true;}
  bool remove(String k){return nvs.erase(k)==1;}
  bool isKey(String k){return nvs.count(k);}
  String getString(String k){return nvs.at(k);}
  size_t putString(String k,String s){nvs[k]=s;return s.size();}
};
using psa_key_attributes_t=int;
using psa_key_id_t=String;
enum {PSA_SUCCESS=0, PSA_ALG_SHA_256, PSA_KEY_ATTRIBUTES_INIT, PSA_KEY_TYPE_HMAC,
      PSA_KEY_USAGE_VERIFY_MESSAGE};
int PSA_ALG_HMAC(int a){return a;}
int psa_crypto_init(){return 0;}
void psa_set_key_type(int*,int){}
void psa_set_key_usage_flags(int*,int){}
void psa_set_key_algorithm(int*,int){}
int psa_import_key(int*,const uint8_t *p,size_t n,String *key){*key=String((const char*)p,n);return 0;}
void psa_destroy_key(String){}
int psa_hash_compute(int,const uint8_t*p,size_t n,uint8_t*out,size_t,size_t*written){
  CC_SHA256(p,n,out);*written=32;return 0;
}
int psa_mac_verify(String key,int,const uint8_t*p,size_t n,uint8_t*tag,size_t len){
  uint8_t digest[32];
  CCHmac(kCCHmacAlgSHA256,key.data(),key.size(),p,n,digest);
  return len==32 ? memcmp(tag,digest,32) : 1;
}
'''

TEST = r'''
#include "ownership.cpp"
String proof(Ownership &board,String key,String action) {
  auto body=board.challenge();
  String nonce=body.substr(body.find("nonce\":\"")+8,32);
  String message="sa1:"+nvs.at("id")+":"+nonce+":"+action;
  uint8_t mac[32];
  CCHmac(kCCHmacAlgSHA256,key.data(),key.size(),message.data(),message.size(),mac);
  return hexString(mac,32);
}
int main(){
  Ownership board;
  board.begin();
  String alice(64,'a'),bob(64,'b');
  assert(!board.verify("READ",proof(board,bob,"READ")));
  assert(board.request(alice) && !board.request(bob));
  assert(board.fingerprint().length()==10);
  board.finish(false);
  assert(!nvs.count("owner"));
  assert(board.request(alice));
  nowMs+=60000;
  board.finish(true);
  assert(!nvs.count("owner"));
  assert(board.request(alice));
  board.finish(true);
  Ownership reboot;
  reboot.begin();
  assert(!reboot.request(bob));
  for(String action:{"READ","NIGHT","DEVICE"}){
    assert(!reboot.verify(action,proof(reboot,bob,action)));
    auto valid=proof(reboot,alice,action);
    assert(reboot.verify(action,valid));
    assert(!reboot.verify(action,valid));
  }
  assert(!reboot.verify("NIGHT",proof(reboot,alice,"READ")));
  auto old=proof(reboot,alice,"DEVICE");
  nowMs+=10000;
  assert(!reboot.verify("DEVICE",old));
  String move="MOVE "+bob;
  assert(!reboot.change(move,proof(reboot,bob,move)));
  assert(!reboot.change(move,proof(reboot,alice,"RELEASE")));
  assert(reboot.change(move,proof(reboot,alice,move)));
  assert(reboot.replacing());
  reboot.finish(false);
  assert(nvs.at("owner")==alice);
  assert(reboot.change(move,proof(reboot,alice,move)));
  reboot.finish(true);
  Ownership moved;
  moved.begin();
  assert(!moved.verify("READ",proof(moved,alice,"READ")));
  assert(moved.verify("READ",proof(moved,bob,"READ")));
  assert(!moved.change("RELEASE",proof(moved,alice,"RELEASE")));
  assert(moved.change("RELEASE",proof(moved,bob,"RELEASE")));
  assert(moved.removing());
  nowMs+=60000;
  moved.finish(true);
  assert(nvs.at("owner")==bob);
  assert(moved.change("RELEASE",proof(moved,bob,"RELEASE")));
  moved.finish(true);
  assert(!nvs.count("owner") && nvs.count("id"));
  assert(moved.request(alice));
}
'''

class OwnershipTests(unittest.TestCase):
    def test_physical_confirmation_and_account_isolation(self):
        with tempfile.TemporaryDirectory() as folder:
            work = pathlib.Path(folder)
            (work/'psa').mkdir()
            (work/'Arduino.h').write_text(PLATFORM)
            for name in ('Preferences.h','esp_random.h','psa/crypto.h'):
                (work/name).touch()
            (work/'test.cpp').write_text(TEST)
            subprocess.run(['clang++','-std=c++17','-I',str(work),'-I',str(ROOT),
                            'test.cpp','-o','check'], cwd=work, check=True)
            subprocess.run(['./check'], cwd=work, check=True)
