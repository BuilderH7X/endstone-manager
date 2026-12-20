#!/bin/sh
set -eu
mkdir -p build/site/assets
cp website/index.html website/quality-of-life.html website/experience.html website/simplicity.html website/surprise.html website/styles.css build/site/
cp resources/branding/favicon.ico build/site/assets/
cp resources/artwork/dashboard_landscape.jpg build/site/assets/landscape.jpg
cp docs/showcase/brand-icon.webp build/site/assets/icon.webp
cp docs/showcase/screenshots/dashboard.webp docs/showcase/screenshots/console.webp \
   docs/showcase/screenshots/addons.webp docs/showcase/screenshots/backup.webp \
   docs/showcase/screenshots/performance.webp docs/showcase/screenshots/surprise-optimization-center.png \
   docs/showcase/screenshots/surprise-extensions.png \
   docs/showcase/screenshots/simplicity-dashboard.png \
   docs/showcase/screenshots/simplicity-marketplace.png \
   docs/showcase/screenshots/simplicity-plugins.png \
   docs/showcase/screenshots/simplicity-addons.png \
   docs/showcase/screenshots/simplicity-configuration.png \
   docs/showcase/screenshots/simplicity-performance.png \
   docs/showcase/screenshots/simplicity-multicore.png \
   docs/showcase/screenshots/simplicity-wizard.png \
   docs/showcase/screenshots/simplicity-network-doctor.png build/site/assets/
cp docs/images/v1.3.0-stage5/02-dashboard-active-dark.png build/site/assets/experience-dashboard.png
cp docs/images/v1.3.0-stage5/04-performance-overview-dark.png build/site/assets/experience-performance.png
cp docs/images/v1.3.0-stage4/04-settings-typography-dark.png build/site/assets/experience-typography.png
cp docs/images/v1.3.0-stage4/06-settings-motion-dark.png build/site/assets/experience-motion.png
cp docs/images/v1.3.1/updater-downloading.png build/site/assets/quality-of-life-updater.png
