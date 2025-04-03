# RR-QSVT Development Container

This directory contains configuration for a development container based on Nix that provides all the dependencies needed for developing RR-QSVT.

## Features

- Uses Nix to provide a reproducible development environment
- Seamlessly integrates with VS Code Remote Containers and JetBrains CLion
- All dependencies are managed through the flake.nix file
- Automatically activates the appropriate environment when the container starts

## Usage

### VS Code

1. Install the "Remote - Containers" extension
2. Open the project folder in VS Code
3. When prompted, click "Reopen in Container" or use the command palette to select "Remote-Containers: Reopen in Container"
4. VS Code will build the container and open the project inside it

### CLion

1. Install the "Remote Development" plugin
2. Go to File > Remote Development > Connect to Dev Container...
3. Select the project folder
4. CLion will build the container and open the project inside it

## Environment Details

The development container includes:
- C++23 compiler (via Nix)
- CMake and Ninja
- QuEST quantum simulator (v4)
- Eigen3 and other required dependencies
- Testing tools (Catch2)
- Documentation tools (Doxygen)

All of these dependencies are specified in the flake.nix file at the root of the project.

## Customization

If you need to add additional dependencies:
1. Update the flake.nix file to include your new dependencies
2. Rebuild the container (VS Code will prompt you to rebuild, or you can use the "Remote-Containers: Rebuild Container" command)

## Troubleshooting

If the container fails to build or start properly:
1. Check the logs in VS Code's "Remote - Containers" output panel
2. Verify that Docker is running correctly on your system
3. Ensure that Nix can be installed and run in your environment