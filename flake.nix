{
  description = "MumblePlus desktop client";

  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";

  outputs = { nixpkgs, ... }: {
    packages = nixpkgs.lib.genAttrs [ "x86_64-linux" "aarch64-linux" ] (system:
      let
        pkgs = nixpkgs.legacyPackages.${system};
        client = import ./default.nix { inherit pkgs; };
      in {
        default = client;
        mumble-plus = client;
      });
  };
}
