{
  "variables": {
    "discord_sdk_include": "<!(node -e \"process.stdout.write(process.env.DISCORD_SOCIAL_SDK_INCLUDE || process.env.DISCORD_SOCIAL_SDK_PATH || require('path').join(process.cwd(), 'sdk', 'include'))\")",
    "discord_sdk_lib": "<!(node -e \"process.stdout.write(process.env.DISCORD_SOCIAL_SDK_LIB || '')\")",
    "discord_sdk_libdir": "<!(node -e \"const p=require('path');const l=process.env.DISCORD_SOCIAL_SDK_LIB;process.stdout.write(l?p.dirname(l):'')\")"
  },
  "targets": [
    {
      "target_name": "discord-social-sdk",
      "sources": ["src/discord-social-sdk.cc"],
      "include_dirs": [
        "<!@(node -p \"require('node-addon-api').include\")",
        "<(discord_sdk_include)"
      ],
      "cflags_cc": ["-std=c++20", "-fexceptions"],
      "cflags_cc!": ["-fno-exceptions"],
      "conditions": [
        ["discord_sdk_lib!=''", {
          "libraries": ["<(discord_sdk_lib)"]
        }],
        ["OS=='win'", {
          "msvs_settings": {
            "VCCLCompilerTool": {
              "AdditionalOptions": ["/std:c++20"],
              "ExceptionHandling": 1
            },
            "VCLinkerTool": {
              "AdditionalDependencies": [
                "ws2_32.lib",
                "bcrypt.lib",
                "crypt32.lib",
                "winhttp.lib",
                "iphlpapi.lib",
                "secur32.lib",
                "advapi32.lib"
              ]
            }
          }
        }],
        ["OS=='mac' and discord_sdk_libdir!=''", {
          "xcode_settings": {
            "OTHER_LDFLAGS": [
              "-Wl,-rpath,@loader_path",
              "-Wl,-rpath,<(discord_sdk_libdir)"
            ]
          }
        }],
        ["OS!='win' and OS!='mac' and discord_sdk_libdir!=''", {
          "ldflags": [
            "-Wl,-rpath,'$$ORIGIN'",
            "-Wl,-rpath,<(discord_sdk_libdir)"
          ]
        }]
      ]
    }
  ]
}
