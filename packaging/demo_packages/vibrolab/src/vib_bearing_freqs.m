% Compute rolling-element bearing fault frequencies (BPFO, BPFI, BSF, FTF) in Hz
function freqs = vib_bearing_freqs(rpm, numBalls, ballDiamMm, pitchDiamMm, contactAngleDeg)
    if nargin < 5, contactAngleDeg = 0; end
    fr = rpm / 60.0;
    ratio = (ballDiamMm / pitchDiamMm) * cos(contactAngleDeg * pi / 180.0);
    freqs = struct();
    freqs.shaftHz = fr;
    freqs.bpfoHz  = 0.5 * numBalls * fr * (1.0 - ratio);
    freqs.bpfiHz  = 0.5 * numBalls * fr * (1.0 + ratio);
    freqs.ftfHz   = 0.5 * fr * (1.0 - ratio);
    freqs.bsfHz   = 0.5 * (pitchDiamMm / ballDiamMm) * fr * (1.0 - (ballDiamMm / pitchDiamMm)^2 * cos(contactAngleDeg * pi / 180.0)^2);
end
