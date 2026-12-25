#pragma once
#include <stdexcept>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#else
#include <sys/socket.h>
#include <netinet/in.h>
#include <unistd.h>
#endif
namespace {
void check_socket(bool success) {
  if (!success) throw std::runtime_error("Failed to allocate a loopback test port");
}
unsigned short free_port(){
#ifdef _WIN32
 static bool initialized=[] {WSADATA data{};return WSAStartup(MAKEWORD(2,2),&data)==0;}();check_socket(initialized);
#endif
 auto s=socket(AF_INET,SOCK_STREAM,0);check_socket(s!=decltype(s)(-1));sockaddr_in address{};address.sin_family=AF_INET;address.sin_addr.s_addr=htonl(INADDR_LOOPBACK);check_socket(bind(s,reinterpret_cast<sockaddr*>(&address),sizeof(address))==0);
#ifdef _WIN32
 int size=sizeof(address);
#else
 socklen_t size=sizeof(address);
#endif
 check_socket(getsockname(s,reinterpret_cast<sockaddr*>(&address),&size)==0);
#ifdef _WIN32
 closesocket(s);
#else
 close(s);
#endif
 return ntohs(address.sin_port);
}
} // namespace
