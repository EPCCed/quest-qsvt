FROM nixos/nix:latest

# Create the clion user with sudo access
RUN adduser --disabled-password --gecos "" clion && \
    mkdir -p /etc/sudoers.d && \
    echo "clion ALL=(ALL) NOPASSWD:ALL" > /etc/sudoers.d/clion && \
    chmod 0440 /etc/sudoers.d/clion

# Install basic tools
RUN nix-channel --add https://nixos.org/channels/nixpkgs-unstable nixpkgs && \
    nix-channel --update && \
    nix-env -iA nixpkgs.git nixpkgs.curl nixpkgs.zsh nixpkgs.oh-my-zsh \
               nixpkgs.direnv nixpkgs.gh nixpkgs.gnupg nixpkgs.jq \
               nixpkgs.sudo nixpkgs.openssh

# Create workspace directory and set permissions
RUN mkdir -p /workspace && \
    chown -R clion:clion /workspace && \
    chmod -R 755 /workspace

# Switch to the clion user for subsequent commands
USER clion
WORKDIR /home/clion

# Set up channels for the clion user
RUN nix-channel --add https://nixos.org/channels/nixpkgs-unstable nixpkgs && \
    nix-channel --update

# Set up zsh for the clion user
RUN mkdir -p ~/.config/nixpkgs && \
    echo '{ allowUnfree = true; }' > ~/.config/nixpkgs/config.nix && \
    nix-env -iA nixpkgs.zsh nixpkgs.oh-my-zsh nixpkgs.git nixpkgs.direnv && \
    chsh -s $(which zsh) && \
    mkdir -p ~/.config/direnv && \
    echo 'source $HOME/.nix-profile/share/nix-direnv/direnvrc' > ~/.config/direnv/direnvrc && \
    mkdir -p ~/.oh-my-zsh/custom/plugins && \
    echo 'eval "$(direnv hook zsh)"' >> ~/.zshrc && \
    echo 'export ZSH_THEME="robbyrussell"' >> ~/.zshrc && \
    echo 'export DISABLE_AUTO_UPDATE="true"' >> ~/.zshrc && \
    echo 'plugins=(git direnv)' >> ~/.zshrc && \
    # Ensure the .zshrc is owned by clion
    touch ~/.zshrc && \
    chown clion:clion ~/.zshrc

# Copy the project's flake files
WORKDIR /workspace
COPY --chown=clion:clion ../flake.nix ../flake.lock /workspace/

# Set up direnv with the project's Nix flake
RUN echo 'use flake' > .envrc && \
    direnv allow

# Configure Git for the clion user
RUN git config --global user.name "CLion User" && \
    git config --global user.email "clion@example.com"

# Create a script to initialize the environment
RUN echo '#!/usr/bin/env zsh\n\
echo "Entering rr-qsvt Nix development environment..."\n\
cd /workspace\n\
direnv allow\n\
eval "$(direnv export zsh)"\n\
echo "Development environment ready!"\n\
exec "$@"' > /home/clion/init-dev-env.sh && \
chmod +x /home/clion/init-dev-env.sh

# Set up CLion-specific requirements
ENV SHELL=/usr/bin/zsh
ENV PATH="/home/clion/.nix-profile/bin:${PATH}"

# Set the default command to zsh
ENTRYPOINT ["/home/clion/init-dev-env.sh"]
CMD ["/usr/bin/zsh"]