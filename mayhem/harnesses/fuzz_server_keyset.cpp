// Fuzz the binary ServerKeyset (evaluation keys) deserializer, as the server
// loads keys uploaded by a client: lib/Bindings/Rust/ffi.h
// `_deserialize_server_keyset` (and Python ServerKeyset.deserialize) do
// Message<ServerKeyset>::readBinaryFromIstream(istream, DESER_OPTIONS) then
// ServerKeyset::fromProto. We then touch every key's buffer (getBuffer()
// decompresses seeded keys through concrete-cpu) and re-serialise.
#include <cstddef>
#include <cstdint>
#include <sstream>
#include <string>

#include "concretelang/Common/Keysets.h"
#include "concretelang/Common/Protocol.h"
#include "kj/exception.h"

using concretelang::keysets::ServerKeyset;
using concretelang::protocol::Message;

// Same reader options as lib/Bindings/Rust/ffi.h DESER_OPTIONS.
static const capnp::ReaderOptions kDeserOptions = {7000000000, 64};

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  Message<concreteprotocol::ServerKeyset> proto;
  std::istringstream is(std::string(reinterpret_cast<const char *>(data), size));
  if (proto.readBinaryFromIstream(is, kDeserOptions).has_failure())
    return -1;
  try {
    ServerKeyset ks = ServerKeyset::fromProto(proto);
    for (auto &k : ks.lweBootstrapKeys)
      (void)k.getBuffer().size();
    for (auto &k : ks.lweKeyswitchKeys)
      (void)k.getBuffer().size();
    for (auto &k : ks.packingKeyswitchKeys)
      (void)k.getBuffer().size();
    (void)ks.toProto().writeBinaryToString();
  } catch (const kj::Exception &) {
  }
  return 0;
}
