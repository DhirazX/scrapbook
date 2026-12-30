{
  description = "scrapbook: pages with notes and a whiteboard, and a journal";

  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixos-26.11";

  # Ready-made builds, put there by .github/workflows/nix.yml. Nix asks before using them.
  nixConfig = {
    extra-substituters = [ "https://dhirazx.cachix.org" ];
    extra-trusted-public-keys = [ "dhirazx.cachix.org-1:PjitUyH5oZyjSVyXXw6Fz/AiPHA04srevB3R5BPdKyU=" ];
  };

  outputs = { self, nixpkgs }:
    let
      lib = nixpkgs.lib;
      forSystems = make: lib.genAttrs [ "x86_64-linux" "aarch64-linux" ]
        (system: make nixpkgs.legacyPackages.${system});
    in
    {
      packages = forSystems (pkgs: {
        default = pkgs.stdenv.mkDerivation {
          pname = "scrapbook";
          version = "0.1.0";

          # Only what the build needs, so a change to the README does not rebuild it.
          src = lib.fileset.toSource {
            root = ./.;
            fileset = lib.fileset.unions [ ./CMakeLists.txt ./LICENSE ./assets ./packaging ./qml ./src ./tests ];
          };

          nativeBuildInputs = [ pkgs.cmake pkgs.ninja pkgs.qt6.wrapQtAppsHook ];
          buildInputs = [ pkgs.qt6.qtbase pkgs.qt6.qtdeclarative pkgs.qt6.qtsvg pkgs.qt6.qtimageformats ];

          # The real app: it keeps its pages in ~/Scrapbook, not in ~/Scrapbook-dev.
          cmakeFlags = [ (lib.cmakeBool "SCRAPBOOK_REAL_DATA" true) ];

          doCheck = true;
          preCheck = ''
            export HOME=$(mktemp -d)
            export QT_PLUGIN_PATH=${lib.makeSearchPath pkgs.qt6.qtbase.qtPluginPrefix (with pkgs.qt6; [ qtbase qtsvg qtimageformats ])}
          '';

          meta = {
            description = "Pages with notes and a whiteboard, and a journal";
            license = lib.licenses.gpl3Plus;
            mainProgram = "scrapbook";
            platforms = lib.platforms.linux;
          };
        };
      });

      # Everything to work on it: `nix develop`, then the presets in the README.
      devShells = forSystems (pkgs: {
        default = pkgs.mkShell {
          inputsFrom = [ self.packages.${pkgs.stdenv.hostPlatform.system}.default ];
        };
      });
    };
}
