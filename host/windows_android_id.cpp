#include "windows_android_id.h"
#include "windows_app_registry.h"
#include "windows_app_store.h"
#include <algorithm>
#include <stdexcept>
#include <system_error>
#include <vector>
#ifdef _WIN32
#include <windows.h>
#endif
namespace bunker::windows {
std::function<std::optional<std::u16string>()> MakeWindowsAndroidIdReader(std::u16string package){
  if(package.empty()||package.front()==u'.'||package.back()==u'.'||package.find(u"..")!=std::u16string::npos||
     !std::all_of(package.begin(),package.end(),[](char16_t c){return(c>=u'a'&&c<=u'z')||(c>=u'A'&&c<=u'Z')||(c>=u'0'&&c<=u'9')||c==u'_'||c==u'.';}))
    throw std::invalid_argument("Android ID registry backing requires an exact bounded package namespace");
  if(package.size()>255)throw std::invalid_argument("Android ID package namespace is too long");
#ifdef _WIN32
  static_assert(sizeof(wchar_t)==sizeof(char16_t));
  auto path=WindowsAppRegistryPath(package)+L"\\SecureSettings";
  auto registry=[path=std::move(path)]()->std::optional<std::u16string>{
    struct Key {HKEY value=nullptr;~Key(){if(value)RegCloseKey(value);}} key;
    auto status=RegOpenKeyExW(HKEY_CURRENT_USER,path.c_str(),0,KEY_QUERY_VALUE|KEY_WOW64_64KEY,&key.value);
    if(status==ERROR_FILE_NOT_FOUND)return {};
    if(status!=ERROR_SUCCESS)throw std::system_error(status,std::system_category(),"Settings.Secure android_id registry open");
    DWORD type=0,bytes=0;
    status=RegQueryValueExW(key.value,L"android_id",nullptr,&type,nullptr,&bytes);
    if(status==ERROR_FILE_NOT_FOUND)return {};
    if(status!=ERROR_SUCCESS)throw std::system_error(status,std::system_category(),"Settings.Secure android_id registry size");
    if(type!=REG_SZ||bytes<sizeof(wchar_t)||bytes%sizeof(wchar_t)||bytes>65536)
      throw std::runtime_error("Settings.Secure android_id registry value has unsupported type/size");
    std::vector<wchar_t> data(bytes/sizeof(wchar_t));DWORD actual=bytes;
    status=RegQueryValueExW(key.value,L"android_id",nullptr,&type,reinterpret_cast<BYTE*>(data.data()),&actual);
    if(status==ERROR_FILE_NOT_FOUND)return {};
    if(status!=ERROR_SUCCESS)throw std::system_error(status,std::system_category(),"Settings.Secure android_id registry read");
    if(type!=REG_SZ||actual<sizeof(wchar_t)||actual%sizeof(wchar_t)||actual>bytes)
      throw std::runtime_error("Settings.Secure android_id registry value changed type/size during read");
    const size_t length=actual/sizeof(wchar_t);
    if(data[length-1]||std::find(data.begin(),data.begin()+length-1,L'\0')!=data.begin()+length-1)
      throw std::runtime_error("Settings.Secure android_id registry value is not one terminated String");
    return std::u16string(data.begin(),data.begin()+length-1);
  };
  // An installation's own file in place of the registry all installations
  // share (windows_app_store.h): the ID as UTF-16, taken over from the
  // registry once where the launcher asks for it.
  const auto dir=WindowsAppStoreDir();
  if(dir.empty())return registry;
  return [file=dir/L"android_id",registry=std::move(registry)]()->std::optional<std::u16string>{
    DWORD status=0;
    if(auto data=ReadAppStoreFile(file,65536,status)){
      if(data->empty()||data->size()%sizeof(char16_t))throw std::runtime_error("Settings.Secure android_id file has an unsupported size");
      std::u16string id(data->size()/sizeof(char16_t),u'\0');std::copy(data->begin(),data->end(),reinterpret_cast<uint8_t*>(id.data()));
      if(id.find(u'\0')!=std::u16string::npos)throw std::runtime_error("Settings.Secure android_id file is not one String");
      return id;
    }
    if(status)throw std::system_error(status,std::system_category(),"Settings.Secure android_id file read");
    if(!WindowsAppStoreImports())return {};
    auto earlier=registry();
    if(earlier&&!earlier->empty()){
      const auto bytes=reinterpret_cast<const uint8_t*>(earlier->data());
      status=WriteAppStoreFile(file,std::vector<uint8_t>(bytes,bytes+earlier->size()*sizeof(char16_t)));
      if(status)throw std::system_error(status,std::system_category(),"Settings.Secure android_id file import");
    }
    return earlier;
  };
#else
  return []()->std::optional<std::u16string>{throw std::runtime_error("Windows Android ID registry backing is unavailable on this host");};
#endif
}
}
