FROM nixos/nix:latest

# Install basic tools
RUN nix-channel --add https://nixos.org/channels/nixpkgs-unstable nixpkgs && \
    nix-channel --update && \
    nix-env -iA nixpkgs.git nixpkgs.curl nixpkgs.zsh nixpkgs.oh-my-zsh \
               nixpkgs.direnv nixpkgs.gh nixpkgs.gnupg nixpkgs.jq \
               nixpkgs.sudo nixpkgs.openssh

# Create workspace directory and set permissions
RUN mkdir -p /workspace

# Set up channels for the clion user
RUN nix-channel --add https://nixos.org/channels/nixpkgs-unstable nixpkgs && \
    nix-channel --update

# Copy the project's flake files
WORKDIR /workspace
COPY ../flake.nix ../flake.lock /workspace/

# Set up direnv with the project's Nix flake
RUN echo 'use flake' > .envrc && \
    direnv allow

# Create a script to initialize the environment
RUN echo '#!/usr/bin/env bash\n\
echo "Entering rr-qsvt Nix development environment..."\n\
cd /workspace\n\
direnv allow\n\
eval "$(direnv export bash)"\n\
echo "Development environment ready!"\n\
exec "$@"' > /init-dev-env.sh && \
chmod +x /init-dev-env.sh

# Set up CLion-specific requirements
ENV SHELL=/usr/bin/bash

# Set the default command to zsh
ENTRYPOINT ["/init-dev-env.sh"]
CMD ["/usr/bin/bash"]