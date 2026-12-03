// CPU regression for private restart state. No renderer or world writes.
#include "llfinalversehistorysession.h"
#include <cassert>
#include <fstream>
#include <iostream>
namespace fs=std::filesystem;
int main(int argc,char**argv){
 assert(argc==2);auto root=fs::absolute(argv[1]);fs::create_directories(root);fs::permissions(root,fs::perms::owner_all);
 auto file=root/"session.json";fs::remove(file);assert(finalverse::history::read(file).empty());
 assert(finalverse::history::write(file,"{\"revision\":\"A\"}"));assert(finalverse::history::read(file)=="{\"revision\":\"A\"}");
 assert(finalverse::history::write(file,"{\"revision\":\"B\"}"));assert(finalverse::history::read(file)=="{\"revision\":\"B\"}");
 auto denied=[&](auto f){bool rejected=false;try{f();}catch(...){rejected=true;}assert(rejected);};
 auto target=root/"target";{std::ofstream f(target);f<<"untouched";}
 fs::remove(file);fs::create_symlink(target,file);denied([&]{finalverse::history::read(file);});assert(!finalverse::history::write(file,"changed"));
 fs::remove(file);assert(finalverse::history::write(file,"ok"));fs::permissions(file,fs::perms::group_read,fs::perm_options::add);
 denied([&]{finalverse::history::read(file);});assert(!finalverse::history::write(file,"changed"));
 fs::remove(file);{std::ofstream f(file);f<<std::string(8193,'x');}fs::permissions(file,fs::perms::owner_read|fs::perms::owner_write);
 denied([&]{finalverse::history::read(file);});assert(!finalverse::history::write(file,std::string(8193,'x')));
 auto alias=root/"alias";fs::remove(alias);fs::create_directory_symlink(root,alias);denied([&]{finalverse::history::read(alias/"session.json");});
 assert(!finalverse::history::write(alias/"session.json","changed"));
 std::cout<<"PASS private history restart, atomic replacement, size limits, permissions, leaf and parent symlink rejection\n";
}
