# 使用vcpkg指定三个库，清单json与本项目根目录同级就不需要修改CMakeLists

# vcpkg.json
{
  "name": "ape-server",
  "version": "1.0.0",
  "builtin-baseline": "a11dd074dac3fa168aa8efb992cbb0220a3dc481",
  "dependencies": [
    "etcd-cpp-apiv3",
    "nlohmann-json",
    "grpc"
  ]
}
