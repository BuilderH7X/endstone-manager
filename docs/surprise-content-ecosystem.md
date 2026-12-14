# Content ecosystem

The project reviewed the extension, one-place import and dependency review concepts of yosifdheef313's LeviLamina Server Manager. This Manager implements its own Qt Widgets controls and C++ inspection logic. [Reference project](https://github.com/yosifdheef313/LeviLamina_Server_Manager)

Import Center reviews one local package at a time. It uses bounded ZIP inspection, the existing Endstone package and Bedrock pack validators, and an offline transaction for installation. A Bedrock world or template is staged as a separate copy. It becomes active only through the separate Worlds workflow. Archives with protected-content indexes are routed out of Import Center. LeviLamina packages with Lip manifests are directed to Lip's dependency workflow. [Lip package instructions](https://levimc.org/lip/guides/installing_dependencies.html)

The built-in LeviMC Catalogue reads the documented public feed and identifies Windows x64 server packages. Release candidates show the provider's declared Bedrock versions and package requirements. The UI links to the provider and matches local Lip ownership to installed mod metadata. A bounded seven-day cache has an offline timestamp and a manual clear control. [Lip catalogue documentation](https://levimc.org/lip/reference/interface.html)
