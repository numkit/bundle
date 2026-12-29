%% Welcome to numkit
% Fast scientific & engineering computing environment (.m & .nk).
% - Open showcase examples via File -> Examples Gallery...
% - Install extension packages via Engine -> Package Manager... (or `pkg avail`)

t = linspace(0, 2 * pi, 400);
y1 = exp(-0.28 * t) .* cos(4 * t);
y2 = exp(-0.28 * t);

figure('Name', 'Welcome — Damped Harmonic Response', 'NumberTitle', 'off');
plot(t, y1, 'LineWidth', 1.8, 'DisplayName', 'e^{-0.28t} cos(4t)');
hold on;
plot(t, y2, '--', 'LineWidth', 1.3, 'DisplayName', '+Envelope');
plot(t, -y2, '--', 'LineWidth', 1.3, 'DisplayName', '-Envelope');
grid on;
xlabel('Time (s)');
ylabel('Amplitude');
title('numkit Quick Start');
legend('show');
