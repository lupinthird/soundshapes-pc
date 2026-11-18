/*
    _____               __  ___          __            ____        _      __
   / ___/__ ___ _  ___ /  |/  /__  ___  / /_____ __ __/ __/_______(_)__  / /_
  / (_ / _ `/  ' \/ -_) /|_/ / _ \/ _ \/  '_/ -_) // /\ \/ __/ __/ / _ \/ __/
  \___/\_,_/_/_/_/\__/_/  /_/\___/_//_/_/\_\\__/\_, /___/\__/_/ /_/ .__/\__/
                                               /___/             /_/
                                             
  See Copyright Notice in gmMachine.h

*/

#include "gmConfig.h"
#include "gmLog.h"
#include "gmMem.h"
#include <cstdio>

gmLog::gmLog() :
  m_mem(1, GMLOG_CHAINSIZE)
{
  m_first = NULL;
  m_last = NULL;
  m_curr = NULL;

  m_memApproxLimit = -1;
  m_textBytes = 0;
}



gmLog::~gmLog()
{
  Reset();
}



void gmLog::Reset()
{
  for(Entry * entry = m_first; entry; entry = entry->m_next)
  {
    delete[] entry->m_text;
  }
  m_first = NULL;
  m_last = NULL;
  m_curr = NULL;
  m_mem.Reset();
  m_textBytes = 0;
}



void gmLog::ResetAndFreeMemory()
{
  Reset();
  m_mem.ResetAndFreeMemory();
}



void GM_CDECL gmLog::LogEntry(const char * a_format, ...)
{
  va_list ap;
  va_start(ap, a_format);
  const int length = std::vsnprintf(NULL, 0, a_format, ap);
  va_end(ap);
  if(length < 0) return;

  if( (m_memApproxLimit > 0) &&
      (m_mem.GetSystemMemUsed() + m_textBytes > (std::size_t)m_memApproxLimit) )
  {
    Reset();
  }

  // add to entry list
  Entry * entry = (Entry *) m_mem.AllocBytes(sizeof(Entry) + sizeof(int), GM_DEFAULT_ALLOC_ALIGNMENT);
  if(entry != NULL)
  {
    const std::size_t bytes = (std::size_t)length + sizeof(GM_NL);
    char * text = GM_NEW(char[bytes]);
    if(text)
    {
      va_start(ap, a_format);
      std::vsnprintf(text, (std::size_t)length + 1, a_format, ap);
      va_end(ap);
      memcpy(text + length, GM_NL, sizeof(GM_NL));
      m_textBytes += bytes;
      entry->m_text = text;
      entry->m_next = NULL;
      if(m_last)
      {
        m_last->m_next = entry;
        m_last = entry;
      }
      else
      {
        m_first = m_last = entry;
      }
    }
  }
}



const char * gmLog::GetEntry(bool &a_first)
{
  if(a_first == true)
  {
    a_first = false;
    m_curr = m_first;
  }

  if(m_curr)
  {
    const char * text = m_curr->m_text;
    m_curr = m_curr->m_next;
    return text;
  }

  return NULL;
}


void gmLog::SetMemLimit(int a_limit)
{
  m_memApproxLimit = a_limit;
}

