#include "stdafx.h"
#include "Deserializer.h"
#include "Committer.h"
#include <WeaselUtility.h>

using namespace weasel;

Deserializer::Ptr Committer::Create(ResponseParser* pTarget) {
  return Deserializer::Ptr(new Committer(pTarget));
}

Committer::Committer(ResponseParser* pTarget) : Deserializer(pTarget) {}

Committer::~Committer() {}

void Committer::Store(Deserializer::KeyType const& key,
                      std::wstring const& value) {
  if (!m_pTarget->p_commit)
    return;
  if (key.size() == 1) {
    *m_pTarget->p_commit = unescape_string(value);
  }
  else if(key.size()==2&&key[1]==L"reading"&&m_pTarget->p_reading&&value.size()<=240&&value.find_first_not_of(L"abcdefghijklmnopqrstuvwxyz '\t")==std::wstring::npos){
    *m_pTarget->p_reading=value;
  }
}
